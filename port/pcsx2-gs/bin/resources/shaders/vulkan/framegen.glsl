// Frame generation: motion between two pictures of the game, and pictures in between.
// Part of ProjectAlteredBeast-PS5-Builder. SPDX-License-Identifier: GPL-3.0-or-later
//
// FrameGen.cpp puts "#version 460 core" and one "#define PASS_x" before this text; every pass has the same bindings.
// Motion is prev -> cur in pixels of pyramid level 0 (the picture made smaller to at most ~1000 columns).
//   F, on cur's grid:  cur(p) looks like prev(p - F(p))
//   B, on prev's grid: prev(p) looks like cur(p + B(p))

layout(set=0, binding=0) uniform sampler2D tex0;
layout(set=0, binding=1) uniform sampler2D tex1;
layout(set=0, binding=2) uniform sampler2D tex2;
layout(set=0, binding=3) uniform sampler2D tex3;
layout(set=0, binding=4) uniform sampler2D tex4;
layout(set=0, binding=5) uniform sampler2D tex5;
layout(set=0, binding=6, rgba8) uniform writeonly image2D outColor;
layout(set=0, binding=7, rgba16f) uniform writeonly image2D outVector;
layout(set=0, binding=8, r32f) uniform writeonly image2D outLuma;
layout(set=0, binding=9, r32ui) uniform uimage2D splatNear;  // the best match that lands in a cell
layout(set=0, binding=10, r32ui) uniform uimage2D splatFront; // the one that moves least like the whole picture
const int BINS = 48;       // bins of motion each way, BIN_SIZE pixels apart
const float BIN_SIZE = 4.0;
layout(set=0, binding=11, std430) buffer Stats
{
	uint blocks, badBlocks, movedBlocks, bestBin;
	uint cut;
	float mainX, mainY; // the motion of the fullest bin
	uint pad;
	uint bins[]; // counts, then sums of x, then sums of y (sixteenths of a pixel, 512 pixels added)
} st;
layout(set=0, binding=12, std430) buffer Ring { uint ring[]; }; // read by the CPU: two words per push

layout(push_constant) uniform Constants
{
	vec2 size;     // of what this pass writes
	vec2 inSize;   // of what it reads
	vec2 base;     // of pyramid level 0
	float t;       // 0 = prev, 1 = cur
	float param;
	ivec4 arg;
};

float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
layout(local_size_x=8, local_size_y=8) in;

#ifdef PASS_COPY // the picture as the game drew it, kept as cur
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (all(lessThan(p, ivec2(size)))) imageStore(outColor, p, vec4(texelFetch(tex0, p, 0).rgb, 1.0));
}
#endif

#ifdef PASS_LUMA // level 0: a box of param x param pixels, four samples each way at most
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(size)))) return;
	const int n = arg.x;
	float s = 0.0;
	for (int y = 0; y < n; y++)
		for (int x = 0; x < n; x++)
			s += luma(textureLod(tex0, (vec2(p) + (vec2(x, y) + 0.5) / float(n)) / size, 0.0).rgb);
	imageStore(outLuma, p, vec4(s / float(n * n)));
}
#endif

#ifdef PASS_COMPARE // did the picture change at all? tex0 = new level 0, tex1 = the level 0 before
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(size)))) return;
	if (abs(texelFetch(tex0, p, 0).r - texelFetch(tex1, p, 0).r) > 0.004) atomicAdd(ring[arg.x * 2 + 1], 1u);
}
#endif

#ifdef PASS_DOWN
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(size)))) return;
	imageStore(outLuma, p, vec4(textureLod(tex0, (vec2(p) + 0.5) / size, 0.0).r));
}
#endif

#ifdef PASS_MOTION
// tex0 = the anchor's level, tex1 = the other picture's, tex2 = vectors of the level above, arg.x = first level?, arg.y = search reach, arg.w = reach of the second search, param = side (-1 F, +1 B)
// One vector for each 4x4 pixels of the level, matched over 8x8.
float anchor[64];
vec2 origin;
void load()
{
	for (int j = 0; j < 4; j++)
		for (int i = 0; i < 4; i++)
		{
			const vec4 g = textureGather(tex0, (origin + vec2(i, j) * 2.0 + 1.0) / inSize);
			const int k = (j * 2) * 8 + i * 2;
			anchor[k] = g.w; anchor[k + 1] = g.z; anchor[k + 8] = g.x; anchor[k + 9] = g.y;
		}
}
float match(vec2 v) // v in pixels of this level
{
	const vec2 at = origin + param * v;
	// outside of the picture nothing can be compared: good enough to follow the neighbours, worse than a real match
	if (any(lessThan(at + 4.0, vec2(0.0))) || any(greaterThan(at + 4.0, inSize))) return 0.02;
	float s = 0.0;
	if (all(equal(fract(v), vec2(0.0))))
	{
		for (int j = 0; j < 4; j++)
			for (int i = 0; i < 4; i++)
			{
				const vec4 g = textureGather(tex1, (at + vec2(i, j) * 2.0 + 1.0) / inSize);
				const int k = (j * 2) * 8 + i * 2;
				s += dot(abs(vec4(anchor[k + 8], anchor[k + 9], anchor[k + 1], anchor[k]) - g), vec4(1.0));
			}
	}
	else
	{
		for (int j = 0; j < 8; j++)
			for (int i = 0; i < 8; i++)
				s += abs(anchor[j * 8 + i] - textureLod(tex1, (at + vec2(i, j) + 0.5) / inSize, 0.0).r);
	}
	return s / 64.0;
}
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(size)))) return;
	origin = vec2(p) * 4.0 - 2.0;
	load();
	const float scale = base.x / inSize.x; // level 0 pixels in one of this level
	const float zero = match(vec2(0.0));
	vec2 best = vec2(0.0), guess = vec2(0.0);
	float bestCost = zero;
	const float smoothness = 0.0012;
	if (arg.x != 0)
	{
		for (int y = -arg.y; y <= arg.y; y++)
			for (int x = -arg.y; x <= arg.y; x++)
			{
				const vec2 v = vec2(x, y);
				const float c = match(v) + smoothness * 0.7 * length(v);
				if (c < bestCost) { bestCost = c; best = v; }
			}
	}
	else
	{
		const vec2 above = (vec2(p) + 0.5) / size;
		const vec2 step = 1.0 / vec2(textureSize(tex2, 0));
		guess = textureLod(tex2, above, 0.0).xy / scale;
		vec2 tried[10];
		int n = 0;
		tried[n++] = vec2(0.0);
		for (int y = -1; y <= 1; y++)
			for (int x = -1; x <= 1; x++)
			{
				// the nearest vector of the level above, not a mix of two motions
				const ivec2 q = clamp(ivec2(above / step) + ivec2(x, y), ivec2(0), textureSize(tex2, 0) - 1);
				const vec2 v = round(texelFetch(tex2, q, 0).xy / scale);
				bool seen = false;
				for (int k = 0; k < n; k++) seen = seen || all(equal(tried[k], v));
				if (seen) continue;
				tried[n++] = v;
				const float c = match(v) + smoothness * min(length(v - guess), 8.0);
				if (c < bestCost) { bestCost = c; best = v; }
			}
		// something small and fast is gone from the levels above: look for it again where nothing fits
		if (arg.w != 0 && bestCost > 0.02)
			for (int y = -arg.w; y <= arg.w; y++)
				for (int x = -arg.w; x <= arg.w; x++)
				{
					const vec2 v = vec2(x, y);
					const float c = match(v) + 0.003 + smoothness * 0.3 * length(v);
					if (c < bestCost) { bestCost = c; best = v; }
				}
		for (int round_ = 0; round_ < arg.y; round_++)
		{
			const vec2 from = best;
			for (int y = -1; y <= 1; y++)
				for (int x = -1; x <= 1; x++)
				{
					if (x == 0 && y == 0) continue;
					const vec2 v = from + vec2(x, y);
					const float c = match(v) + smoothness * min(length(v - guess), 8.0);
					if (c < bestCost) { bestCost = c; best = v; }
				}
			if (all(equal(from, best))) break;
		}
	}
	float cost = match(best);
	if (arg.z != 0 && cost > 0.002) // level 0: a fraction of a pixel, from the parabola through three matches each way
	{
		const float l = match(best - vec2(1, 0)), r = match(best + vec2(1, 0)), u = match(best - vec2(0, 1)), d = match(best + vec2(0, 1));
		const vec2 bend = vec2(l + r, u + d) - 2.0 * cost;
		vec2 f = vec2(bend.x > 1e-4 ? 0.5 * (l - r) / bend.x : 0.0, bend.y > 1e-4 ? 0.5 * (u - d) / bend.y : 0.0);
		f = round(clamp(f, vec2(-0.5), vec2(0.5)) * 8.0) / 8.0;
		if (any(notEqual(f, vec2(0.0))))
		{
			const float c = match(best + f);
			if (c < cost) { cost = c; best += f; }
		}
	}
	imageStore(outVector, p, vec4(best * scale, cost, zero));
}
#endif

#ifdef PASS_SMOOTH // the vector of the neighbourhood that is closest to all the others, but only where it matches about as well
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(size)))) return;
	vec4 n[9];
	for (int i = 0; i < 9; i++) n[i] = texelFetch(tex0, clamp(p + ivec2(i % 3 - 1, i / 3 - 1), ivec2(0), ivec2(size) - 1), 0);
	float bestSum = 1e9;
	int best = 4;
	for (int i = 0; i < 9; i++)
	{
		float s = 0.0;
		for (int j = 0; j < 9; j++) s += min(distance(n[i].xy, n[j].xy), 16.0) / (0.004 + n[j].z);
		if (s < bestSum) { bestSum = s; best = i; }
	}
	vec4 o = n[4];
	// a block without a good match (uncovered, or without texture) follows the others
	if (o.z > 0.015 || distance(o.xy, n[best].xy) < 2.0 || abs(o.w - o.z) < 0.004) o.xy = n[best].xy;
	imageStore(outVector, p, o);
}
#endif

#ifdef PASS_STATS // the motion most blocks have, and whether this is another scene. tex0 = F, tex1 = B
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(size)))) return;
	const vec4 f = texelFetch(tex0, p, 0);
	atomicAdd(st.blocks, 1u);
	if (f.w > 0.015)
	{
		atomicAdd(st.movedBlocks, 1u);
		const ivec2 q = clamp(ivec2((vec2(p) * 4.0 + 2.0 - f.xy) / 4.0), ivec2(0), ivec2(size) - 1);
		const bool lost = f.z > 0.01 && distance(texelFetch(tex1, q, 0).xy, f.xy) > 6.0;
		if (lost || (f.z > 0.045 && f.z > f.w * 0.35)) atomicAdd(st.badBlocks, 1u);
	}
	const ivec2 b = clamp(ivec2(floor(f.xy / BIN_SIZE + 0.5)) + BINS / 2, ivec2(0), ivec2(BINS - 1));
	atomicAdd(st.bins[b.y * BINS + b.x], 1u);
	const uvec2 sum = uvec2((clamp(f.xy, vec2(-500.0), vec2(500.0)) + 512.0) * 16.0);
	atomicAdd(st.bins[BINS * BINS + b.y * BINS + b.x], sum.x);
	atomicAdd(st.bins[2 * BINS * BINS + b.y * BINS + b.x], sum.y);
}
#endif

#ifdef PASS_DECIDE // one group
void main()
{
	if (gl_LocalInvocationIndex != 0u) return;
	uint most = 0u, at = uint((BINS / 2) * BINS + BINS / 2);
	for (int i = 0; i < BINS * BINS; i++)
		if (st.bins[i] > most) { most = st.bins[i]; at = uint(i); }
	st.bestBin = at;
	st.mainX = most == 0u ? 0.0 : float(st.bins[at + uint(BINS * BINS)]) / float(most) / 16.0 - 512.0;
	st.mainY = most == 0u ? 0.0 : float(st.bins[at + uint(2 * BINS * BINS)]) / float(most) / 16.0 - 512.0;
	st.cut = (st.movedBlocks * 4u > st.blocks && st.badBlocks * 100u > st.movedBlocks * 45u) ? 1u : 0u;
}
#endif

vec2 dominant() { return vec2(st.mainX, st.mainY); }

#ifdef PASS_DISPLAY
// Where the status display is: it stands still in a scene that moves. tex0 = prev, tex1 = cur (level 0), tex2 = F.
// Two pixels are added around it for its soft edge.
bool still(ivec2 q)
{
	const ivec2 most = ivec2(size) - 1;
	for (int i = 0; i < 5; i++)
	{
		const ivec2 r = clamp(q + ivec2(i == 1 ? 1 : i == 2 ? -1 : 0, i == 3 ? 1 : i == 4 ? -1 : 0), ivec2(0), most);
		if (abs(texelFetch(tex0, r, 0).r - texelFetch(tex1, r, 0).r) > 0.003) return false;
	}
	return true;
}
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(size)))) return;
	float found = 0.0;
	if (arg.x == 0 && st.movedBlocks * 3u > st.blocks)
		for (int i = 0; i < 9 && found == 0.0; i++)
		{
			const ivec2 q = p + (ivec2(i % 3, i / 3) - 1) * 2;
			if (!still(q)) continue;
			// a plain surface of the scene does not change either, but it fits the motion around it, and the display does not
			vec2 v = texelFetch(tex2, clamp(q / 4, ivec2(0), textureSize(tex2, 0) - 1), 0).xy;
			if (length(v) < 0.6) { found = 1.0; continue; }
			if (length(v) < 1.5) v = dominant();
			const float c = texelFetch(tex1, clamp(q, ivec2(0), ivec2(size) - 1), 0).r;
			if (abs(textureLod(tex0, (vec2(q) + 0.5 - v) / size, 0.0).r - c) > 0.08 || abs(textureLod(tex1, (vec2(q) + 0.5 + v) / size, 0.0).r - c) > 0.08) found = 1.0;
		}
	imageStore(outLuma, p, vec4(found));
}
#endif

#ifdef PASS_SPLAT // where each block of F (arg.x = 0) and B (1) is at time t; tex0 = its field
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(inSize)))) return;
	const vec4 f = texelFetch(tex0, p, 0);
	const vec2 at = vec2(p) * 4.0 + 2.0 + (arg.x == 0 ? -(1.0 - t) : t) * f.xy;
	const uint index = uint(p.y * int(inSize.x) + p.x) | (uint(arg.x) << 16);
	const uint cost = uint(clamp(f.z * 4000.0, 0.0, 255.0));
	// 0 = most unlike the picture's own motion; a poor match does not count as a front
	const float apart = distance(f.xy, dominant());
	const uint rank = (f.z < 0.03 && f.w > f.z * 1.5 + 0.004) || length(f.xy) < 0.5 ? uint(clamp(255.0 - apart * 4.0, 0.0, 255.0)) : 255u;
	const ivec2 cell = ivec2(floor(at / 4.0 - 0.5));
	for (int i = 0; i < 4; i++)
	{
		const ivec2 c = cell + ivec2(i & 1, i >> 1);
		if (any(lessThan(c, ivec2(0))) || any(greaterThanEqual(c, ivec2(size)))) continue;
		imageAtomicMin(splatNear, c, (cost << 17) | index);
		imageAtomicMin(splatFront, c, (rank << 17) | index);
	}
}
#endif

#ifdef PASS_SELECT
// The motion through each 2x2 pixels of level 0 at time t. tex0 = prev, tex1 = cur (level 0), tex2 = F, tex3 = B, tex4 = DISPLAY's
// Writes the motion, how much of cur to take, and how far to trust it (negative: a still pixel, keep it).
ivec2 grid;
vec2 here;
vec2 best = vec2(0.0);
float bestScore = 1e9, bestDiff = 1.0, bestMix = 0.0, zeroDiff = 1.0;
const vec2 taps[9] = vec2[9](vec2(0, 0), vec2(2, 0), vec2(-2, 0), vec2(0, 2), vec2(0, -2), vec2(1.5, 1.5), vec2(-1.5, 1.5), vec2(1.5, -1.5), vec2(-1.5, -1.5));
vec2 seen[24];
int seenCount = 0;
vec2 global, inward;

void consider(vec2 v)
{
	for (int i = 0; i < seenCount; i++)
		if (distance(seen[i], v) < 0.3) return;
	if (seenCount < 24) seen[seenCount++] = v;
	const vec2 a = here - t * v, b = here + (1.0 - t) * v;
	float d = 0.0, n = 0.0;
	bool hidA = false, hidB = false;
	int stillA = 0, stillB = 0;
	const bool moves = dot(v, v) > 4.0;
	for (int i = 0; i < 9; i++)
	{
		const vec2 ta = (a + taps[i]) / base, tb = (b + taps[i]) / base;
		const float pa = textureLod(tex0, ta, 0.0).r, cb = textureLod(tex1, tb, 0.0).r;
		if (moves)
		{
			// an end on the status display hides what moves under it
			// (its plain parts are not in DISPLAY's picture: there, still and not matching the other end gives them away)
			const bool qa = abs(pa - textureLod(tex1, ta, 0.0).r) < 0.003, qb = abs(cb - textureLod(tex0, tb, 0.0).r) < 0.003, differ = abs(pa - cb) > 0.03;
			const bool sa = textureLod(tex4, ta, 0.0).r > 0.01 || (qa && differ), sb = textureLod(tex4, tb, 0.0).r > 0.01 || (qb && differ);
			stillA += qa || sa ? 1 : 0;
			stillB += qb || sb ? 1 : 0;
			if (i == 0) { hidA = sa; hidB = sb; }
			if (sa || sb) continue;
		}
		d += min(abs(pa - cb), 0.25);
		n += 1.0;
	}
	const bool scene = distance(v, global) < 3.0;
	d = n > 4.5 ? d / n : scene ? 0.02 : 0.12; // hardly anything to compare next to the display: then the scene's own motion
	// does the motion measured at each end agree with this one? If only one end does, the other is covered there
	const vec2 fb = textureLod(tex2, b / base, 0.0).xy, ba = textureLod(tex3, a / base, 0.0).xy;
	const float reach = 1.5 + 0.12 * length(v);
	const bool inA = all(greaterThanEqual(a, vec2(0.0))) && all(lessThan(a, base)), inB = all(greaterThanEqual(b, vec2(0.0))) && all(lessThan(b, base));
	const bool okB = inB && distance(texelFetch(tex2, clamp(ivec2(b / 4.0), ivec2(0), grid - 1), 0).xy, v) < reach;
	const bool okA = inA && distance(texelFetch(tex3, clamp(ivec2(a / 4.0), ivec2(0), grid - 1), 0).xy, v) < reach;
	if (dot(v, v) < 0.01) zeroDiff = d;
	float score = d, m = t;
	if (okA && okB) score = d - 0.0006 * min(distance(v, global), 24.0); // two ends agree: of two such, the one in front
	else if (okB) { score = min(d, 0.05) + 0.012; m = d > 0.012 ? 1.0 : t; }
	else if (okA) { score = min(d, 0.05) + 0.012; m = d > 0.012 ? 0.0 : t; }
	else score = d + ((hidA || hidB) && scene ? 0.006 : 0.03);
	if (hidA != hidB) m = hidA ? 1.0 : 0.0;
	if (hidA && hidB) score = 0.06; // the display is at both ends
	if (inA != inB)
	{
		// came in over the border, or left: only one picture has it, so go by the motion further in
		m = inB ? 1.0 : 0.0;
		score = (inB ? stillB : stillA) > 4 ? 0.06 : 0.022 + 0.0006 * min(distance(v, inward), 30.0);
	}
	if (score < bestScore) { bestScore = score; best = v; bestDiff = d; bestMix = m; }
}
void crossing(vec2 v)
{
	const vec2 a = here - t * v, b = here + (1.0 - t) * v;
	float d = 0.0, moved = 0.0;
	for (int i = 0; i < 9; i++)
	{
		const float pa = textureLod(tex0, (a + taps[i]) / base, 0.0).r, cb = textureLod(tex1, (b + taps[i]) / base, 0.0).r;
		d += abs(pa - cb) / 9.0;
		moved += (abs(pa - textureLod(tex1, (a + taps[i]) / base, 0.0).r) + abs(cb - textureLod(tex0, (b + taps[i]) / base, 0.0).r)) / 18.0;
	}
	// both ends match, and both ends are places that changed
	if (moved > 0.02 && moved > d * 4.0 && d < bestScore) { bestScore = d; best = v; }
}
void fromSplat(uint s)
{
	if (s == 0xffffffffu) return;
	const int i = int(s & 0xffffu);
	const ivec2 q = ivec2(i % grid.x, i / grid.x);
	consider((s & 0x10000u) == 0u ? texelFetch(tex2, q, 0).xy : texelFetch(tex3, q, 0).xy);
}
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(size)))) return;
	if (st.cut != 0u) { imageStore(outVector, p, vec4(0.0, 0.0, 1.0, 1.0)); return; }
	grid = textureSize(tex2, 0);
	global = dominant();
	here = (vec2(p) + 0.5) * base / size;
	// nothing changed around here: a picture of the status display, or a scene that stands still
	float still = 0.0;
	for (int i = 0; i < 9; i++)
	{
		const vec2 at = (here + taps[i]) / base;
		still = max(still, abs(textureLod(tex0, at, 0.0).r - textureLod(tex1, at, 0.0).r));
	}
	if (still < 0.006)
	{
		// unless something small crossed it between the two pictures: it was before this place and is past it
		const ivec2 cell = clamp(ivec2(here / 4.0), ivec2(0), grid - 1);
		for (int y = -1; y <= 1; y++)
			for (int x = -1; x <= 1; x++)
			{
				const uint s = imageLoad(splatFront, clamp(cell + ivec2(x, y), ivec2(0), grid - 1)).r;
				if (s == 0xffffffffu || (s >> 17) >= 240u) continue;
				const int i = int(s & 0xffffu);
				const ivec2 q = ivec2(i % grid.x, i / grid.x);
				const vec2 v = (s & 0x10000u) == 0u ? texelFetch(tex2, q, 0).xy : texelFetch(tex3, q, 0).xy;
				if (length(v) > 3.0) crossing(v);
			}
		if (bestScore < 0.02) { imageStore(outVector, p, vec4(best, t, 1.0)); return; }
		imageStore(outVector, p, vec4(0.0, 0.0, 1.0, -1.0));
		return;
	}
	const ivec2 cell = clamp(ivec2(here / 4.0), ivec2(0), grid - 1);
	const ivec2 toward = ivec2(fract(here.x / 4.0) < 0.5 ? -1 : 1, fract(here.y / 4.0) < 0.5 ? -1 : 1);
	for (int i = 0; i < 4; i++)
	{
		const ivec2 c = clamp(cell + ivec2((i & 1) * toward.x, (i >> 1) * toward.y), ivec2(0), grid - 1);
		fromSplat(imageLoad(splatNear, c).r);
		fromSplat(imageLoad(splatFront, c).r);
	}
	fromSplat(imageLoad(splatFront, clamp(cell - ivec2(toward.x, 0), ivec2(0), grid - 1)).r);
	fromSplat(imageLoad(splatFront, clamp(cell - ivec2(0, toward.y), ivec2(0), grid - 1)).r);
	inward = texelFetch(tex2, clamp(cell + ivec2(normalize(base * 0.5 - here + 0.01) * 12.0), ivec2(0), grid - 1), 0).xy;
	consider(inward);
	consider(vec2(0.0));
	consider(texelFetch(tex2, cell, 0).xy);
	consider(texelFetch(tex3, cell, 0).xy);
	consider(global);
	// something that changes inside the status display: fade it, do not drag it along
	if (bestDiff > 0.02 && dot(best, best) > 0.0)
	{
		float around = 0.0;
		for (int i = 0; i < 16; i++) around += textureLod(tex4, (here + vec2(cos(float(i) * 0.3927), sin(float(i) * 0.3927)) * (12.0 + 10.0 * float(i % 4))) / base, 0.0).r;
		// and fire or smoke, which has no motion to follow: fading is calmer than a wrong move
		if (around > 3.5 || (bestMix == t && zeroDiff < bestDiff * 1.6)) { best = vec2(0.0); bestMix = t; }
	}
	imageStore(outVector, p, vec4(best, bestMix, clamp(1.0 - bestDiff * 12.0, 0.02, 1.0)));
}
#endif

#ifdef PASS_CALM
// Limbs that swing, thin things and what was hidden a moment ago have no motion to be found, and a picture made of such pieces tears them. There
// one of the two pictures is taken as it is, only moved along with everything around: this is that motion, without steps, and where to do it.
// tex0 = F, tex1 = B, tex2 = SELECT's
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(size)))) return;
	const vec2 here = vec2(p) * 4.0 + 2.0;
	const ivec2 last = textureSize(tex2, 0) - 1, blocks = textureSize(tex0, 0) - 1;
	vec2 sum = vec2(0.0);
	float weight = 0.0, bad = 0.0;
	for (int y = -4; y <= 4; y++)
		for (int x = -4; x <= 4; x++)
		{
			const vec2 o = vec2(x, y) * 6.0, at = here + o;
			if (any(lessThan(at, vec2(0.0))) || any(greaterThanEqual(at, base))) continue;
			const float g = exp(-dot(o, o) / 400.0);
			const vec4 s = texelFetch(tex2, clamp(ivec2(at / 2.0), ivec2(0), last), 0);
			sum += s.xy * g;
			weight += g;
			if (s.w < 0.0) continue; // stands still
			const vec4 f = texelFetch(tex0, clamp(ivec2((at + (1.0 - t) * s.xy) / 4.0), ivec2(0), blocks), 0);
			const vec4 b = texelFetch(tex1, clamp(ivec2((at - t * s.xy) / 4.0), ivec2(0), blocks), 0);
			const float lost = max(f.w > 0.012 ? f.z : 0.0, b.w > 0.012 ? b.z : 0.0);
			bad += g * max(smoothstep(0.025, 0.055, (1.0 - s.w) / 12.0), smoothstep(0.008, 0.022, lost));
		}
	weight = max(weight, 0.001);
	imageStore(outVector, p, vec4(sum / weight, smoothstep(0.05, 0.22, bad / weight), 1.0));
}
#endif

#ifdef PASS_COMPOSE // tex0 = the scene at time t, tex1 = the new picture's scene, tex4 = the new picture with the status display
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(size)))) return;
	vec3 c = texelFetch(tex0, p, 0).rgb;
	if (arg.z != 0) // made of two pictures, each read between its pixels: softer than they are. Sharpened, but not past its neighbours
	{
		const ivec2 last = ivec2(size) - 1;
		vec3 sum = vec3(0.0), low = c, high = c;
		const ivec2 way[4] = ivec2[4](ivec2(1, 0), ivec2(-1, 0), ivec2(0, 1), ivec2(0, -1));
		for (int i = 0; i < 4; i++)
		{
			const vec3 n = texelFetch(tex0, clamp(p + way[i], ivec2(0), last), 0).rgb;
			sum += n, low = min(low, n), high = max(high, n);
		}
		const vec3 room = (high - low) * 0.25;
		c = clamp(c + (c - sum * 0.25) * t, max(low - room, vec3(0.0)), min(high + room, vec3(1.0)));
	}
	if (arg.x != 0)
	{
		const vec3 full = texelFetch(tex4, p, 0).rgb, over = full - texelFetch(tex1, p, 0).rgb;
		const float much = max(abs(over.r), max(abs(over.g), abs(over.b)));
		if (much > 0.006) c = mix(clamp(c + over, 0.0, 1.0), full, smoothstep(0.03, 0.12, much));
	}
	imageStore(outColor, p, vec4(c, 1.0));
}
#endif

#ifdef PASS_SYNTH // the picture at time t. tex0 = prev, tex1 = cur (whole pictures), tex2 = SELECT's, tex3 = DISPLAY's
bool onDisplay(vec2 at) { return textureLod(tex3, at, 0.0).r > 0.01; }
void main()
{
	const ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, ivec2(size)))) return;
	const vec3 now = texelFetch(tex1, p, 0).rgb;
	const vec3 full = texelFetch(tex4, p, 0).rgb;
	if (st.cut != 0u) { imageStore(outColor, p, vec4(full, 1.0)); return; }
	const vec3 was = texelFetch(tex0, p, 0).rgb;
	const vec2 uv = (vec2(p) + 0.5) / size, cells = vec2(textureSize(tex2, 0));
	const vec2 at = uv * cells - 0.5, f = fract(at);
	const vec3 change = abs(now - was);
	const bool same = max(change.r, max(change.g, change.b)) < 0.012;
	vec3 sum = vec3(0.0);
	float weight = 0.0, still = 0.0;
	for (int i = 0; i < 4; i++)
	{
		const ivec2 o = ivec2(i & 1, i >> 1);
		const vec4 m = texelFetch(tex2, clamp(ivec2(floor(at)) + o, ivec2(0), ivec2(cells) - 1), 0);
		const float area = (o.x == 0 ? 1.0 - f.x : f.x) * (o.y == 0 ? 1.0 - f.y : f.y) + 0.002;
		if (m.w < 0.0) still += area;
		const vec2 v = m.xy / base;
		vec3 a = textureLod(tex0, uv - t * v, 0.0).rgb, b = textureLod(tex1, uv + (1.0 - t) * v, 0.0).rgb;
		float off = dot(abs(a - b), vec3(0.3333));
		float k = m.z;
		float w = area;
		if (dot(m.xy, m.xy) > 4.0)
		{
			// an end that lies on the status display (it stands still over a moving scene), says nothing about what is under it
			const bool sa = onDisplay(uv - t * v), sb = onDisplay(uv + (1.0 - t) * v);
			if (sa != sb && off > 0.02) k = sa ? 1.0 : 0.0;
			if (sa && sb) { a = was; b = now; k = t; off = 0.1; }
		}
		if (k > 0.001 && k < 0.999) w *= exp(-off * 14.0) + 0.01; // both ends must agree here
		else w *= 0.35;
		sum += mix(a, b, k) * w;
		weight += w;
	}
	vec3 c = sum / weight;
	const vec4 calm = textureLod(tex5, uv, 0.0);
	if (calm.z > 0.004) c = mix(c, t < 0.5 ? textureLod(tex0, uv - t * calm.xy / base, 0.0).rgb : textureLod(tex1, uv + (1.0 - t) * calm.xy / base, 0.0).rgb, calm.z);
	if (same && still > 0.2) c = now;
	if (arg.x != 0)
	{
		// what the status display and the menus did to the picture: their faint parts are added, the rest is taken as it is
		const vec3 over = full - now;
		const float much = max(abs(over.r), max(abs(over.g), abs(over.b)));
		if (much > 0.006) c = mix(clamp(c + over, 0.0, 1.0), full, smoothstep(0.03, 0.12, much));
	}
	imageStore(outColor, p, vec4(c, 1.0));
}
#endif
