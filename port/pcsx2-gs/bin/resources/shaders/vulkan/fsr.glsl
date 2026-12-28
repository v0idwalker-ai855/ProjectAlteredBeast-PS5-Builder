#version 460 core
#extension GL_EXT_samplerless_texture_functions : require

// The picture's way to the screen's resolution: AMD FidelityFX Super Resolution 1 (EASU, then RCAS), and a light clean-up for films.
// EASU and RCAS follow ffx_fsr1.h v1.20210629, with one fetch per tap instead of gathers:
// Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and / or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

layout(push_constant) uniform const_buffer
{
	vec4 scale;      // a pixel of the output -> its place in the source: xy factor, zw offset
	ivec4 source;    // xy the source rectangle's corner, zw its last pixel
	vec4 amount;     // x sharpness (RCAS), y grain (EASU), z strength (films)
};

layout(set = 0, binding = 0) uniform texture2D imgSrc;
layout(set = 0, binding = 1, rgba8) uniform writeonly image2D imgDst;
layout(constant_id = 0) const int mode = 0; // 0 EASU, 1 RCAS, 2 films, 3 made smaller

layout(local_size_x = 16, local_size_y = 16) in;

vec3 load(ivec2 p)
{
	return texelFetch(imgSrc, clamp(p + source.xy, source.xy, source.zw), 0).rgb;
}

float luma(vec3 c)
{
	return c.b * 0.5 + (c.r * 0.5 + c.g);
}

void direction(inout vec2 dir, inout float len, float w, float a, float b, float c, float d, float e)
{
	const float dirX = d - b;
	const float dirY = e - a;
	float lenX = clamp(abs(dirX) / max(max(abs(d - c), abs(c - b)), 1.0 / 32768.0), 0.0, 1.0);
	float lenY = clamp(abs(dirY) / max(max(abs(e - c), abs(c - a)), 1.0 / 32768.0), 0.0, 1.0);
	dir += vec2(dirX, dirY) * w;
	len += (lenX * lenX + lenY * lenY) * w;
}

void tap(inout vec3 sum, inout float weight, vec2 off, vec2 dir, vec2 len, float lob, float clp, vec3 c)
{
	const vec2 v = vec2(dot(off, dir), dot(off, vec2(-dir.y, dir.x))) * len;
	const float d2 = min(dot(v, v), clp);
	float wB = 2.0 / 5.0 * d2 - 1.0;
	float wA = lob * d2 - 1.0;
	wB *= wB;
	wA *= wA;
	wB = 25.0 / 16.0 * wB - (25.0 / 16.0 - 1.0);
	sum += c * (wB * wA);
	weight += wB * wA;
}

vec3 easu(ivec2 ip)
{
	vec2 pp = vec2(ip) * scale.xy + scale.zw;
	const vec2 fp = floor(pp);
	pp -= fp;
	const ivec2 o = ivec2(fp);
	//    b c
	//  e f g h
	//  i j k l
	//    n o
	const vec3 b = load(o + ivec2(0, -1)), c = load(o + ivec2(1, -1));
	const vec3 e = load(o + ivec2(-1, 0)), f = load(o), g = load(o + ivec2(1, 0)), h = load(o + ivec2(2, 0));
	const vec3 i = load(o + ivec2(-1, 1)), j = load(o + ivec2(0, 1)), k = load(o + ivec2(1, 1)), l = load(o + ivec2(2, 1));
	const vec3 n = load(o + ivec2(0, 2)), q = load(o + ivec2(1, 2));
	const float bL = luma(b), cL = luma(c), eL = luma(e), fL = luma(f), gL = luma(g), hL = luma(h);
	const float iL = luma(i), jL = luma(j), kL = luma(k), lL = luma(l), nL = luma(n), qL = luma(q);

	vec2 dir = vec2(0.0);
	float len = 0.0;
	direction(dir, len, (1.0 - pp.x) * (1.0 - pp.y), bL, eL, fL, gL, jL);
	direction(dir, len, pp.x * (1.0 - pp.y), cL, fL, gL, hL, kL);
	direction(dir, len, (1.0 - pp.x) * pp.y, fL, iL, jL, kL, nL);
	direction(dir, len, pp.x * pp.y, gL, jL, kL, lL, qL);

	const float d2 = dot(dir, dir);
	dir = d2 < 1.0 / 32768.0 ? vec2(1.0, 0.0) : dir * inversesqrt(d2);
	len *= 0.5;
	len *= len;
	const float stretch = 1.0 / max(abs(dir.x), abs(dir.y));
	const vec2 len2 = vec2(1.0 + (stretch - 1.0) * len, 1.0 - 0.5 * len);
	const float lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;
	const float clp = 1.0 / lob;

	vec3 sum = vec3(0.0);
	float weight = 0.0;
	tap(sum, weight, vec2(0.0, -1.0) - pp, dir, len2, lob, clp, b);
	tap(sum, weight, vec2(1.0, -1.0) - pp, dir, len2, lob, clp, c);
	tap(sum, weight, vec2(-1.0, 1.0) - pp, dir, len2, lob, clp, i);
	tap(sum, weight, vec2(0.0, 1.0) - pp, dir, len2, lob, clp, j);
	tap(sum, weight, vec2(0.0, 0.0) - pp, dir, len2, lob, clp, f);
	tap(sum, weight, vec2(-1.0, 0.0) - pp, dir, len2, lob, clp, e);
	tap(sum, weight, vec2(1.0, 1.0) - pp, dir, len2, lob, clp, k);
	tap(sum, weight, vec2(2.0, 1.0) - pp, dir, len2, lob, clp, l);
	tap(sum, weight, vec2(2.0, 0.0) - pp, dir, len2, lob, clp, h);
	tap(sum, weight, vec2(1.0, 0.0) - pp, dir, len2, lob, clp, g);
	tap(sum, weight, vec2(1.0, 2.0) - pp, dir, len2, lob, clp, q);
	tap(sum, weight, vec2(0.0, 2.0) - pp, dir, len2, lob, clp, n);
	return clamp(sum / weight, min(min(f, g), min(j, k)), max(max(f, g), max(j, k)));
}

vec3 rcas(ivec2 ip)
{
	const vec3 b = load(ip + ivec2(0, -1)), d = load(ip + ivec2(-1, 0)), e = load(ip), f = load(ip + ivec2(1, 0)), h = load(ip + ivec2(0, 1));
	const vec3 mn = min(min(b, d), min(f, h)), mx = max(max(b, d), max(f, h));
	const vec3 hitMin = min(mn, e) / max(4.0 * mx, vec3(1.0 / 32768.0));
	const vec3 hitMax = (1.0 - max(mx, e)) / min(4.0 * mn - 4.0, vec3(-1.0 / 32768.0));
	const vec3 lobes = max(-hitMin, hitMax);
	const float lobe = max(-(0.25 - 1.0 / 16.0), min(max(lobes.r, max(lobes.g, lobes.b)), 0.0)) * amount.x;
	return (lobe * (b + d + h + f) + e) / (4.0 * lobe + 1.0);
}

// A film's own pixel (x, y) in the enlarged picture: the middle of its block
vec3 film(ivec2 p)
{
	const vec2 at = (vec2(p) + 0.5) * scale.xy;
	const ivec2 a = ivec2(floor(at - 0.25)), b = ivec2(floor(at + 0.25));
	return (load(a) + load(ivec2(b.x, a.y)) + load(ivec2(a.x, b.y)) + load(b)) * 0.25;
}

// MPEG's block edges, ringing and bands are small steps: only what is near in place and in colour is averaged, so real edges stay
vec3 clean(ivec2 ip)
{
	const vec3 mid = film(ip);
	vec3 sum = mid;
	float weight = 1.0;
	const float range = amount.z;
	for (int y = -2; y <= 2; y++)
		for (int x = -2; x <= 2; x++)
			if (x != 0 || y != 0)
			{
				const vec3 c = film(ip + ivec2(x, y));
				const vec3 d = (c - mid) / range;
				const float w = exp(-float(x * x + y * y) * 0.22 - dot(d, d));
				sum += c * w;
				weight += w;
			}
	return sum / weight;
}

// A picture drawn larger than the screen, made smaller: each pixel is the mean of what it covers (up to two pixels each way)
vec3 smaller(ivec2 ip)
{
	const vec2 from = vec2(ip) * scale.xy, to = from + scale.xy;
	const ivec2 first = ivec2(floor(from));
	vec3 sum = vec3(0.0);
	float weight = 0.0;
	for (int y = 0; y < 4; y++)
		for (int x = 0; x < 4; x++)
		{
			const vec2 a = vec2(first + ivec2(x, y));
			const vec2 part = max(min(to, a + 1.0) - max(from, a), vec2(0.0));
			const float w = part.x * part.y;
			if (w > 0.0)
			{
				sum += load(ivec2(a)) * w;
				weight += w;
			}
		}
	return sum / weight;
}

float noise(ivec2 p)
{
	return fract(52.9829189 * fract(dot(vec2(p), vec2(0.06711056, 0.00583715)))) - 0.5;
}

void main()
{
	const ivec2 ip = ivec2(gl_GlobalInvocationID.xy);
	vec3 c;
	if (mode == 0)
		c = easu(ip) + noise(ip) * amount.y;
	else if (mode == 1)
		c = rcas(ip);
	else if (mode == 2)
		c = clean(ip);
	else
		c = smaller(ip);
	imageStore(imgDst, ip, vec4(clamp(c, 0.0, 1.0), 1.0));
}
