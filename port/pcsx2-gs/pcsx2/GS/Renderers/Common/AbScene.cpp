// Part of ProjectAlteredBeast-PS5-Builder. SPDX-License-Identifier: GPL-3.0-or-later
#include "AbScene.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>

AbScene g_ab_scene;

namespace
{
	constexpr float kWide = 512, kHigh = 448;
	constexpr int kRun = 4; // vertices in a row that must look alike

	// A few threads for what is done vertex by vertex: the renderer's own has no time to spare in a full scene
	class Crew
	{
	public:
		void Run(u32 n, u32 piece, const std::function<void(u32, u32)>& work)
		{
			if (n <= piece)
				return work(0, n);
			{
				std::lock_guard lock(m_lock);
				if (m_threads.empty())
					for (int i = 0; i < 3; i++)
						m_threads.emplace_back([this] { Loop(); }).detach();
				m_work = &work, m_n = n, m_piece = piece, m_at = 0, m_turn++, m_busy = 3;
			}
			m_wake.notify_all();
			Take();
			std::unique_lock lock(m_lock);
			m_done.wait(lock, [this] { return m_busy == 0; });
		}

	private:
		void Take()
		{
			for (u32 at; (at = m_at.fetch_add(m_piece)) < m_n;)
				(*m_work)(at, std::min(at + m_piece, m_n));
		}
		void Loop()
		{
			std::unique_lock lock(m_lock);
			for (u64 seen = 0;;)
			{
				m_wake.wait(lock, [&] { return m_turn != seen; });
				seen = m_turn;
				lock.unlock();
				Take();
				lock.lock();
				if (--m_busy == 0)
					m_done.notify_one();
			}
		}
		std::mutex m_lock;
		std::condition_variable m_wake, m_done;
		std::vector<std::thread> m_threads;
		const std::function<void(u32, u32)>* m_work = nullptr;
		std::atomic<u32> m_at{0};
		u32 m_n = 0, m_piece = 1;
		u64 m_turn = 0;
		int m_busy = 0;
	};
	Crew& Hands()
	{
		static Crew* const crew = new Crew; // its threads outlive everything here
		return *crew;
	}

	// a and b of a x = b, 4 unknowns, 3 right sides
	bool Solve(double a[4][4], double b[4][3], double x[3][4])
	{
		int row[4] = {0, 1, 2, 3};
		for (int c = 0; c < 4; c++)
		{
			int p = c;
			for (int r = c + 1; r < 4; r++)
				if (std::abs(a[row[r]][c]) > std::abs(a[row[p]][c]))
					p = r;
			std::swap(row[c], row[p]);
			const double d = a[row[c]][c];
			if (std::abs(d) < 1e-14)
				return false;
			for (int r = 0; r < 4; r++)
			{
				if (r == c)
					continue;
				const double f = a[row[r]][c] / d;
				for (int k = c; k < 4; k++)
					a[row[r]][k] -= f * a[row[c]][k];
				for (int k = 0; k < 3; k++)
					b[row[r]][k] -= f * b[row[c]][k];
			}
		}
		for (int c = 0; c < 4; c++)
			for (int k = 0; k < 3; k++)
				x[k][c] = b[row[c]][k] / a[row[c]][c];
		return true;
	}
}

void AbScene::Scene::Clear()
{
	draws.clear(), verts.clear(), indices.clear(), points.clear(), keys.clear(), runs.clear(), table.clear(), next.clear();
}

bool AbScene::Hold(GSTexture* t)
{
	if (m_giving || m_idle > 3 || !t->IsTexture() || (m_scene[0].draws.empty() && m_scene[1].draws.empty()) || m_scene[m_now].held.size() > 2000)
		return false;
	m_scene[m_now].held.push_back(t);
	return true;
}

void AbScene::Give(Scene& s)
{
	m_giving = true;
	for (GSTexture* t : s.held)
		g_gs_device->Recycle(t);
	s.held.clear();
	m_giving = false;
}

void AbScene::Forget()
{
	for (Scene& s : m_scene)
		s.Clear(), Give(s);
}

void AbScene::Free()
{
	Forget();
	for (GSTexture*& t : m_rt)
		delete t, t = nullptr;
	delete m_ds;
	delete m_copy;
	m_ds = m_copy = nullptr;
}

void AbScene::Record(const GSHWDrawConfig& conf, u32 key, bool textured, u32 ofx, u32 ofy, bool self, bool effect)
{
	Scene& s = m_scene[m_now];
	if (s.draws.empty())
	{
		s.ofx = ofx, s.ofy = ofy;
		s.clear = conf.rt->GetState() == GSTexture::State::Cleared ? conf.rt->GetClearColor() : 0;
		m_idle = 0;
	}
	if (s.draws.size() > 4000 || s.verts.size() + conf.nverts > 400000)
		return;
	Draw d{conf, static_cast<u32>(s.verts.size()), conf.nverts, static_cast<u32>(s.indices.size()), conf.nindices, key, textured, self, effect};
	s.verts.insert(s.verts.end(), conf.verts, conf.verts + conf.nverts);
	s.indices.insert(s.indices.end(), conf.indices, conf.indices + conf.nindices);
	d.rev = conf.tex ? conf.tex->m_ab_rev : 0, d.pal = conf.pal ? conf.pal->m_ab_rev : 0;
	s.draws.push_back(d);
}

// Screen positions back to what they were before the division by the distance. Q is one over that distance, and so is depth, but for a scale.
void AbScene::Points(Scene& s)
{
	double n = 0, sq = 0, sz = 0, sqq = 0, sqz = 0;
	for (const Draw& d : s.draws)
		if (d.textured && !d.effect)
			for (u32 i = 0; i < d.nv; i++)
			{
				const GSVertex& v = s.verts[d.v0 + i];
				const double q = v.RGBAQ.Q, z = v.XYZ.Z;
				n++, sq += q, sz += z, sqq += q * q, sqz += q * z;
			}
	const double den = n * sqq - sq * sq;
	s.zb = den > 0 ? (n * sqz - sq * sz) / den : 0;
	s.za = n > 0 ? (sz - s.zb * sq) / n : 0;
	// an effect may lie in the world as all the rest does, or flat on the screen, without a distance: that one stays where it is
	for (Draw& d : s.draws)
		if (d.effect)
		{
			double off = 0, deep = 0;
			for (u32 i = d.v0; i < d.v0 + d.nv; i++)
				off += std::abs(s.za + s.zb * s.verts[i].RGBAQ.Q - s.verts[i].XYZ.Z), deep += s.verts[i].XYZ.Z;
			d.flat = !d.textured || off > .02 * deep + d.nv * 64.0;
			if (d.flat)
				d.key = ~1u;
		}
	s.points.resize(s.verts.size());
	s.keys.resize(s.verts.size());
	Hands().Run(static_cast<u32>(s.draws.size()), 16, [&](u32 from, u32 to) {
		for (u32 n = from; n < to; n++)
		{
			const Draw& d = s.draws[n];
			for (u32 i = d.v0; i < d.v0 + d.nv; i++)
			{
				const GSVertex& v = s.verts[i];
				float q = v.RGBAQ.Q;
				if (!d.textured && s.zb != 0)
					q = static_cast<float>((v.XYZ.Z - s.za) / s.zb);
				q = q > 1e-9f ? q : 1e-9f;
				const float w = 1.0f / q;
				s.points[i] = {(static_cast<int>(v.XYZ.X) - static_cast<int>(s.ofx)) / 16.0f, (static_cast<int>(v.XYZ.Y) - static_cast<int>(s.ofy)) / 16.0f, w,
					d.textured ? v.ST.S * w : v.RGBAQ.R / 255.0f, d.textured ? v.ST.T * w : v.RGBAQ.G / 255.0f};
				s.keys[i] = d.key;
			}
		}
	});
	Table(s);
}

// Every vertex by its look and that of the ones after it. Made once: this picture's is what the next one is looked up in.
void AbScene::Table(Scene& s)
{
	const u32 n = static_cast<u32>(s.points.size());
	std::vector<u64>& one = s.runs;
	one.resize(n);
	Hands().Run(n, 4096, [&](u32 from, u32 to) {
		const auto part = [](float f) { return static_cast<u64>(static_cast<s64>(std::floor(std::clamp(f, -1e6f, 1e6f) * 512.0f + 0.37f))); };
		for (u32 i = from; i < to; i++)
			one[i] = (part(s.points[i].s) * 0x9E3779B97F4A7C15ull) ^ (part(s.points[i].t) * 0xC2B2AE3D27D4EB4Full) ^ (s.keys[i] * 0x165667B19E3779F9ull);
	});
	for (u32 i = 0; i < n; i++) // each from itself and the ones after, which are still as they were
	{
		if (i + kRun > n)
		{
			one[i] = 0;
			continue;
		}
		u64 v = 0;
		for (int k = 0; k < kRun; k++)
			v = (v ^ one[i + k]) * 0xFF51AFD7ED558CCDull, v ^= v >> 32;
		one[i] = v | 1;
	}
	u32 size = 1024;
	while (size < n * 2)
		size *= 2;
	s.table.assign(size, {0, ~0u, 0});
	s.next.assign(n, ~0u);
	for (u32 i = n; i-- > 0;)
	{
		if (!s.runs[i])
			continue;
		u32 at = static_cast<u32>(s.runs[i] >> 20) & (size - 1);
		while (s.table[at].key && s.table[at].key != s.runs[i])
			at = (at + 1) & (size - 1);
		Place& p = s.table[at];
		p.key = s.runs[i], s.next[i] = p.first, p.first = i, p.count++;
	}
}

const AbScene::Place* AbScene::Find(const Scene& s, u64 key)
{
	const u32 mask = static_cast<u32>(s.table.size()) - 1;
	for (u32 at = static_cast<u32>(key >> 20) & mask; s.table[at].key; at = (at + 1) & mask)
		if (s.table[at].key == key)
			return &s.table[at];
	return nullptr;
}

// The camera's movement: one linear map of the world as this picture sees it to the world as the last one saw it, from what stands still.
bool AbScene::Camera(const Scene& cur, const Scene& prev, const std::vector<std::pair<u32, u32>>& same)
{
	if (same.size() < 24)
		return false;
	std::vector<u8> in(same.size(), 1);
	std::vector<float> error(same.size()), sorted;
	for (int round = 0; round < 12; round++)
	{
		double a[4][4] = {}, b[4][3] = {};
		for (size_t i = 0; i < same.size(); i++)
		{
			if (!in[i])
				continue;
			const Point &c = cur.points[same[i].first], &p = prev.points[same[i].second];
			// every point counts as it is seen, near or far
			const double k = 1.0 / c.w, h[4] = {c.x / kWide, c.y / kWide, 1.0, k}, g = p.w * k, y[3] = {p.x / kWide * g, p.y / kWide * g, g};
			for (int r = 0; r < 4; r++)
			{
				for (int q = 0; q < 4; q++)
					a[r][q] += h[r] * h[q];
				for (int q = 0; q < 3; q++)
					b[r][q] += h[r] * y[q];
			}
		}
		if (!Solve(a, b, m_to_prev))
			return false;
		for (size_t i = 0; i < same.size(); i++)
		{
			const Point &c = cur.points[same[i].first], &p = prev.points[same[i].second];
			const double h[4] = {c.x / kWide * c.w, c.y / kWide * c.w, c.w, 1.0};
			double o[3] = {};
			for (int r = 0; r < 3; r++)
				for (int q = 0; q < 4; q++)
					o[r] += m_to_prev[r][q] * h[q];
			error[i] = o[2] > 1e-6 ? static_cast<float>(std::hypot(o[0] / o[2] * kWide - p.x, o[1] / o[2] * kWide - p.y)) : 1e9f;
		}
		sorted = error;
		static_cast<void>(round);
		std::nth_element(sorted.begin(), sorted.begin() + sorted.size() * 55 / 100, sorted.end());
		const float limit = std::max(sorted[sorted.size() * 55 / 100], 0.15f);
		for (size_t i = 0; i < same.size(); i++)
			in[i] = error[i] <= limit;
		if (round >= 5 && limit <= 0.1501f)
			break;
		if (round == 11 && limit > 4.0f)
			return false;
	}
	// and back
	double a[4][4], b[4][3] = {}, inverse[3][4];
	for (int r = 0; r < 3; r++)
		for (int q = 0; q < 4; q++)
			a[r][q] = m_to_prev[r][q];
	a[3][0] = a[3][1] = a[3][2] = 0, a[3][3] = 1;
	// a x = e: the columns of the inverse, three rows of it at a time
	double at[4][4];
	for (int r = 0; r < 4; r++)
		for (int q = 0; q < 4; q++)
			at[r][q] = a[q][r];
	for (int r = 0; r < 3; r++)
		b[r][r] = 1;
	if (!Solve(at, b, inverse))
		return false;
	std::memcpy(m_to_cur, inverse, sizeof m_to_cur);
	return true;
}

// a vertex through the camera's movement, without the last division: what is behind the camera has its place too
struct Way
{
	float m[3][4];
	explicit Way(const double from[3][4])
	{
		for (int r = 0; r < 3; r++)
			for (int q = 0; q < 4; q++)
				m[r][q] = static_cast<float>(from[r][q] * (r < 2 ? kWide : 1.0) / (q < 2 ? kWide : 1.0));
	}
	template <class F, class P>
	F operator()(const P& p) const
	{
		const float x = p.x * p.w, y = p.y * p.w;
		return {m[0][0] * x + m[0][1] * y + m[0][2] * p.w + m[0][3], m[1][0] * x + m[1][1] * y + m[1][2] * p.w + m[1][3],
			m[2][0] * x + m[2][1] * y + m[2][2] * p.w + m[2][3]};
	}
};

bool AbScene::Match(Scene& cur, Scene& prev)
{
	const u32 nc = static_cast<u32>(cur.points.size()), np = static_cast<u32>(prev.points.size());
	found = 0, vertices = nc;
	if (nc < 100 || np < 100 || prev.table.empty())
		return false;
	std::vector<std::pair<u32, u32>> same;
	u32 known = 0;
	for (const Place& c : cur.table)
		if (c.key)
			if (const Place* p = Find(prev, c.key))
			{
				known += c.count;
				if (c.count == 1 && p->count == 1)
					same.push_back({c.first, p->first});
			}
	m_cut = known * 4 < nc;
	if (m_cut)
		return false;
	std::erase_if(same, [&](const auto& p) { return cur.keys[p.first] == ~1u; });
	if (same.size() > 1600) // as good as all of them
	{
		const size_t step = same.size() / 1200;
		size_t n = 0;
		for (size_t i = 0; i < same.size(); i += step)
			same[n++] = same[i];
		same.resize(n);
	}
	m_camera = Camera(cur, prev, same);
	if (!m_camera)
		return false;

	const Way back(m_to_prev), on(m_to_cur);
	m_was.resize(nc), m_is.resize(nc), m_found.assign(nc, 0), m_from.assign(nc, ~0u), m_will.resize(np);
	std::atomic<u32> all{0};
	Hands().Run(static_cast<u32>(cur.draws.size()), 8, [&](u32 from, u32 to) {
		std::vector<float> xs, ys;
		u32 sum = 0;
		for (u32 n = from; n < to; n++)
		{
			const Draw& d = cur.draws[n];
			const u32 end = d.v0 + d.nv;
			u32 last = ~0u, step = 0;
			float dx = 0, dy = 0;
			const auto alike = [&](u32 i, u32 j) {
				return j < np && cur.keys[i] == prev.keys[j] && std::abs(prev.points[j].s - cur.points[i].s) < 0.002f && std::abs(prev.points[j].t - cur.points[i].t) < 0.002f;
			};
			for (u32 i = d.v0; i < end; i++)
			{
				const Point& c = cur.points[i];
				m_is[i] = {c.x * c.w, c.y * c.w, c.w};
				m_was[i] = d.flat ? m_is[i] : back.operator()<Far>(c);
			}
			if (d.flat)
				continue;
			const auto seen = [&](u32 i) { return Far{m_was[i].x / m_was[i].w, m_was[i].y / m_was[i].w, m_was[i].w}; };
			xs.clear(), ys.clear();
			for (u32 i = d.v0; i < end; i++)
			{
				if (!(m_was[i].w > 1e-6f))
				{
					last = ~0u;
					continue;
				}
				const Far at = seen(i);
				u32 take = ~0u;
				if (last != ~0u && alike(i, last + 1))
				{
					const Point& p = prev.points[last + 1];
					if (std::hypot(p.x - at.x - dx, p.y - at.y - dy) < 10.0f + 0.5f * std::hypot(dx, dy))
						take = last + 1;
				}
				if (take == ~0u && step && alike(i, i + step)) // things come in the same order, mostly
				{
					const Point& p = prev.points[i + step];
					if (std::abs(p.x - at.x) + std::abs(p.y - at.y) < 4.0f && std::abs(p.w - at.w) < 0.1f * at.w)
						take = i + step;
				}
				if (take == ~0u && cur.runs[i])
					if (const Place* place = Find(prev, cur.runs[i]))
					{
						// Several of a kind look the same: the one whose next vertices lie nearest as well, not this vertex's nearest alone,
						// or a leg goes to the neighbour's body
						struct Try { float far; u32 j; } near_[4];
						int kept = 0, tries = 0;
						for (u32 j = place->first; j != ~0u && tries < 256; j = prev.next[j], tries++)
						{
							const Point& p = prev.points[j];
							const float ex = p.x - at.x, ey = p.y - at.y, e = ex * ex + ey * ey;
							if (!(e < 8100.0f) || (kept == 4 && e >= near_[3].far)) // further than that nothing goes in one picture
								continue;
							int to_ = kept < 4 ? kept++ : 3;
							for (; to_ > 0 && near_[to_ - 1].far > e; to_--)
								near_[to_] = near_[to_ - 1];
							near_[to_] = {e, j};
						}
						const auto apart = [&](u32 of, u32 j) {
							const Far to_ = seen(of);
							const float r = prev.points[j].w / to_.w;
							return std::hypot(prev.points[j].x - to_.x, prev.points[j].y - to_.y) + 20.0f * std::max(r, 1.0f / r) - 20.0f;
						};
						float best = 1e9f;
						for (int k_ = 0; k_ < kept; k_++)
						{
							const u32 j = near_[k_].j;
							float cost = apart(i, j), counted = 1;
							if (cost > 90.0f)
								continue;
							if (kept > 1)
								for (u32 k = 2; k < 40 && i + k < end; k += 3)
								{
									if (!alike(i + k, j + k) || !(m_was[i + k].w > 1e-6f))
										break;
									cost += apart(i + k, j + k);
									counted++;
								}
							cost = cost / counted + 12.0f / counted;
							if (cost < best)
								best = cost, take = j;
						}
					}
				last = take;
				if (take == ~0u)
				{
					dx = dy = 0;
					continue;
				}
				const Point& p = prev.points[take];
				dx = p.x - at.x, dy = p.y - at.y;
				m_found[i] = 1, m_from[i] = take, sum++, step = take - i;
				xs.push_back(dx), ys.push_back(dy);
			}
			// how the whole of it moved, for the vertices of it that were not found
			float mx = 0, my = 0;
			if (xs.size() * 2 > d.nv)
			{
				std::nth_element(xs.begin(), xs.begin() + xs.size() / 2, xs.end()), std::nth_element(ys.begin(), ys.begin() + ys.size() / 2, ys.end());
				mx = xs[xs.size() / 2], my = ys[ys.size() / 2];
				if (std::abs(mx) < 0.4f && std::abs(my) < 0.4f)
					mx = my = 0;
			}
			// a triangle does not grow by half in one picture: one of its corners is another's
			for (u32 k = 0; k + 2 < d.ni; k += 3)
			{
				const u32 v[3] = {d.v0 + cur.indices[d.i0 + k], d.v0 + cur.indices[d.i0 + k + 1], d.v0 + cur.indices[d.i0 + k + 2]};
				for (int e = 0; e < 3; e++)
				{
					const u32 a = v[e], b = v[(e + 1) % 3];
					if (!m_found[a] || !m_found[b])
						continue;
					const Point &ca = cur.points[a], &cb = cur.points[b], &pa = prev.points[m_from[a]], &pb = prev.points[m_from[b]];
					const Far sa = seen(a), sb = seen(b);
					const float now = std::hypot(sa.x - sb.x, sa.y - sb.y), then = std::hypot(pa.x - pb.x, pa.y - pb.y);
					static_cast<void>(ca), static_cast<void>(cb);
					if (std::abs(now - then) > 14.0f + 0.5f * std::min(now, then))
					{
						const float oa = std::hypot(pa.x - sa.x - mx, pa.y - sa.y - my), ob = std::hypot(pb.x - sb.x - mx, pb.y - sb.y - my);
						m_found[oa > ob ? a : b] = 0;
					}
				}
			}
			for (u32 i = d.v0; i < end; i++)
			{
				if (m_found[i])
				{
					const Point& p = prev.points[m_from[i]];
					const Far at = seen(i);
					// what stands still goes with the camera exactly, without the steps of the console's positions
					if (std::abs(p.x - at.x) >= 0.4f || std::abs(p.y - at.y) >= 0.4f)
						m_was[i] = {p.x * p.w, p.y * p.w, p.w};
				}
				else
					m_was[i].x += mx * m_was[i].w, m_was[i].y += my * m_was[i].w;
			}
		}
		all += sum;
	});
	found = all;

	// what the camera turned away from: the game no longer draws it, but it is still to be seen on its way out
	m_gone.assign(prev.indices.size() / 3 + 1, 0);
	Hands().Run(static_cast<u32>(prev.draws.size()), 8, [&](u32 from, u32 to) {
		for (u32 n = from; n < to; n++)
		{
			const Draw& d = prev.draws[n];
			for (u32 i = d.v0; i < d.v0 + d.nv; i++)
				m_will[i] = on.operator()<Far>(prev.points[i]);
			if (d.flat)
				continue;
			for (u32 k = 0; k + 2 < d.ni; k += 3)
			{
				u32 out = 15;
				for (int e = 0; e < 3; e++)
				{
					const Far& p = m_will[d.v0 + prev.indices[d.i0 + k + e]];
					out &= p.w < 1e-3f ? 15u : (p.x < p.w ? 1u : 0u) | (p.x > (kWide - 1) * p.w ? 2u : 0u) | (p.y < p.w ? 4u : 0u) | (p.y > (kHigh - 1) * p.w ? 8u : 0u);
				}
				m_gone[(d.i0 + k) / 3] = out != 0;
			}
		}
	});
	return true;
}

// a place in the console's own numbers; sq and tq are the texture coordinates
void AbScene::Put(const Scene& s, const Far& p, bool textured, float sq, float tq, GSVertex& out) const
{
	const float q = 1.0f / p.w;
	out.XYZ.X = static_cast<u16>(std::clamp(p.x * q * 16.0f + s.ofx, 0.0f, 65535.0f) + 0.5f), out.XYZ.Y = static_cast<u16>(std::clamp(p.y * q * 16.0f + s.ofy, 0.0f, 65535.0f) + 0.5f);
	out.XYZ.Z = static_cast<u32>(std::clamp(s.za + s.zb * q, 0.0, 16777215.0));
	if (textured)
		out.ST.S = sq * q, out.ST.T = tq * q, out.RGBAQ.Q = q;
}

// m_i holds triangles of d; those with a corner behind the camera, or too far out, are cut off there. Leaving them out took the floor away from
// under the player's feet whenever its triangle reached past the camera.
void AbScene::Cut(const Scene& s, const Draw& d, const std::vector<Far>& at)
{
	struct Corner { Far p; float s, t, c[4], f; };
	Corner in[12], out[12];
	size_t n = 0;
	const size_t count = m_i.size();
	std::vector<u16> more;
	for (size_t k = 0; k + 2 < count; k += 3)
	{
		const u16 v[3] = {m_i[k], m_i[k + 1], m_i[k + 2]};
		if (!m_out[d.v0 + v[0]] && !m_out[d.v0 + v[1]] && !m_out[d.v0 + v[2]])
		{
			m_i[n] = v[0], m_i[n + 1] = v[1], m_i[n + 2] = v[2], n += 3;
			continue;
		}
		int c = 3;
		for (int e = 0; e < 3; e++)
		{
			const u32 i = d.v0 + v[e];
			const GSVertex& g = s.verts[i];
			in[e] = {at[i], s.points[i].s, s.points[i].t, {float(g.RGBAQ.R), float(g.RGBAQ.G), float(g.RGBAQ.B), float(g.RGBAQ.A)}, float(g.FOG)};
		}
		for (int plane = 0; plane < 5 && c >= 3; plane++)
		{
			const auto side = [&](const Far& p) {
				switch (plane)
				{
					case 0: return p.w - m_near;
					case 1: return p.x + kGuard * p.w;
					case 2: return kGuard * p.w - p.x;
					case 3: return p.y + kGuard * p.w;
					default: return kGuard * p.w - p.y;
				}
			};
			int m = 0;
			for (int e = 0; e < c; e++)
			{
				const Corner &a = in[e], &b = in[(e + 1) % c];
				const float da = side(a.p), db = side(b.p);
				if (da >= 0)
					out[m++] = a;
				if ((da >= 0) != (db >= 0))
				{
					const float t = da / (da - db);
					const auto mix = [t](float x, float y) { return x + (y - x) * t; };
					Corner& o = out[m++];
					o = {{mix(a.p.x, b.p.x), mix(a.p.y, b.p.y), mix(a.p.w, b.p.w)}, mix(a.s, b.s), mix(a.t, b.t), {}, mix(a.f, b.f)};
					for (int q = 0; q < 4; q++)
						o.c[q] = mix(a.c[q], b.c[q]);
					if (plane == 0)
						o.p.w = m_near;
				}
			}
			std::copy(out, out + m, in);
			c = m;
		}
		if (c < 3 || m_v.size() + c > 65000)
			continue;
		const u16 first = static_cast<u16>(m_v.size());
		for (int e = 0; e < c; e++)
		{
			GSVertex g = s.verts[d.v0 + v[2]];
			Put(s, in[e].p, d.textured, in[e].s, in[e].t, g);
			g.RGBAQ.R = static_cast<u8>(in[e].c[0] + .5f), g.RGBAQ.G = static_cast<u8>(in[e].c[1] + .5f), g.RGBAQ.B = static_cast<u8>(in[e].c[2] + .5f), g.RGBAQ.A = static_cast<u8>(in[e].c[3] + .5f);
			g.FOG = static_cast<decltype(g.FOG)>(in[e].f + .5f);
			m_v.push_back(g);
		}
		for (int e = 1; e + 1 < c; e++)
			more.insert(more.end(), {first, static_cast<u16>(first + e), static_cast<u16>(first + e + 1)});
	}
	m_i.resize(n);
	m_i.insert(m_i.end(), more.begin(), more.end());
}

bool AbScene::Replay(Scene& cur, Scene& prev, float t, GSTexture* rt, GSTexture* ds)
{
	const auto draw = [&](const Draw& d) {
		if (m_i.empty())
			return;
		GSHWDrawConfig conf = d.conf;
		conf.rt = rt, conf.ds = ds;
		conf.verts = m_v.data(), conf.nverts = static_cast<u32>(m_v.size());
		conf.indices = m_i.data(), conf.nindices = static_cast<u32>(m_i.size());
		if (conf.require_full_barrier)
			conf.require_full_barrier = false, conf.require_one_barrier = true;
		conf.drawlist = nullptr, conf.drawlist_bbox = nullptr;
		conf.drawarea = conf.scissor;
		if (d.self)
		{
			if (m_copy && m_copy->GetSize() != rt->GetSize())
				delete m_copy, m_copy = nullptr;
			if (!m_copy && !(m_copy = g_gs_device->CreateTexture(rt->GetWidth(), rt->GetHeight(), 1, rt->GetFormat())))
				return;
			g_gs_device->CopyRect(rt, m_copy, GSVector4i(0, 0, rt->GetWidth(), rt->GetHeight()), 0, 0);
			conf.tex = m_copy;
		}
		g_gs_device->RenderHW(conf);
	};
	// every vertex on its way from a (t = 0) to b (t = 1)
	const auto place = [&](const Scene& s, const Draw& d, const Far* a, const Far* b) {
		bool any = false;
		for (u32 i = d.v0; i < d.v0 + d.nv; i++)
		{
			const Far p = {a[i].x + (b[i].x - a[i].x) * t, a[i].y + (b[i].y - a[i].y) * t, a[i].w + (b[i].w - a[i].w) * t};
			m_at[i] = p;
			m_all[i] = s.verts[i];
			if (d.flat)
			{
				m_out[i] = 0;
				continue;
			}
			any |= (m_out[i] = Outside(p));
			if (!m_out[i])
				Put(s, p, d.textured, s.points[i].s, s.points[i].t, m_all[i]);
		}
		return any;
	};
	const auto nearest = [](const Scene& s) { // nearer than this the depth has no number
		const double room = 16777215.0 - s.za;
		return std::max(1e-4f, s.zb > 0 && room > 0 ? static_cast<float>(s.zb / room) : 1e-4f);
	};
	const auto ready = [&](size_t n) {
		if (m_at.size() < n)
			m_at.resize(n), m_all.resize(n), m_out.resize(n);
	};
	std::vector<Far> old;
	const auto left = [&](bool blended) {
		m_near = nearest(prev);
		ready(prev.verts.size());
		for (const Draw& d : prev.draws)
		{
			if (d.conf.blend.enable != blended)
				continue;
			m_i.clear();
			for (u32 k = 0; k + 2 < d.ni; k += 3)
				if (m_gone[(d.i0 + k) / 3])
					m_i.insert(m_i.end(), {prev.indices[d.i0 + k], prev.indices[d.i0 + k + 1], prev.indices[d.i0 + k + 2]});
			if (m_i.empty())
				continue;
			if (old.size() < prev.points.size())
				old.resize(prev.points.size());
			for (u32 i = d.v0; i < d.v0 + d.nv; i++)
				old[i] = {prev.points[i].x * prev.points[i].w, prev.points[i].y * prev.points[i].w, prev.points[i].w};
			const bool any = place(prev, d, old.data(), m_will.data());
			m_v.assign(m_all.begin() + d.v0, m_all.begin() + d.v0 + d.nv);
			if (any)
				Cut(prev, d, m_at);
			draw(d);
		}
	};
	g_gs_device->ClearRenderTarget(rt, cur.clear);
	g_gs_device->ClearDepth(ds, 0.0f);
	left(false);
	m_near = nearest(cur);
	ready(cur.verts.size());
	std::vector<u8> any(cur.draws.size());
	Hands().Run(static_cast<u32>(cur.draws.size()), 16, [&](u32 from, u32 to) {
		for (u32 n = from; n < to; n++)
			any[n] = place(cur, cur.draws[n], m_was.data(), m_is.data());
	});
	for (size_t n = 0; n < cur.draws.size(); n++)
	{
		const Draw& d = cur.draws[n];
		m_v.assign(m_all.begin() + d.v0, m_all.begin() + d.v0 + d.nv);
		m_i.assign(cur.indices.begin() + d.i0, cur.indices.begin() + d.i0 + d.ni);
		if (any[n])
			Cut(cur, d, m_at);
		draw(d);
	}
	left(true);
	return true;
}

bool AbScene::Finish(const std::vector<float>& times)
{
	const auto start = std::chrono::steady_clock::now();
	Scene &cur = m_scene[m_now], &prev = m_scene[m_now ^ 1];
	m_cut = false;
	bool ok = !cur.draws.empty();
	if (ok)
	{
		Points(cur);
		ok = !prev.draws.empty() && !times.empty() && Match(cur, prev);
	}
	if (ok)
	{
		GSTexture *const rt = cur.draws[0].conf.rt, *const ds = cur.draws[0].conf.ds;
		if (m_ds && m_ds->GetSize() != ds->GetSize())
			delete m_ds, m_ds = nullptr;
		if (!m_ds)
			m_ds = g_gs_device->CreateDepthStencil(ds->GetSize(), false, false);
		ok = m_ds != nullptr;
		for (size_t i = 0; ok && i < times.size() && i < MOST; i++)
		{
			if (m_rt[i] && (m_rt[i]->GetSize() != rt->GetSize() || m_rt[i]->GetFormat() != rt->GetFormat()))
				delete m_rt[i], m_rt[i] = nullptr;
			if (!m_rt[i])
				m_rt[i] = g_gs_device->CreateRenderTarget(rt->GetSize(), rt->GetFormat(), false, false);
			ok = m_rt[i] && Replay(cur, prev, times[i], m_rt[i], m_ds);
		}
	}
#ifndef __PROSPERO__
	if (static const bool say = std::getenv("AB_FG_DUMP") != nullptr; say)
		for (Scene* s : {&cur, &prev})
		{
			u32 stale = 0, target = 0, pal = 0, first = 0;
			for (const Draw& d : s->draws)
				if (d.conf.tex)
				{
					if (d.conf.tex->m_ab_rev != d.rev && !first)
						first = d.nv;
					stale += d.conf.tex->m_ab_rev != d.rev, target += !d.conf.tex->IsTexture(), pal += d.conf.pal && d.conf.pal->m_ab_rev != d.pal;
				}
			std::fprintf(stderr, "[stale] %s draws %zu stale %u (first %u) palettes %u from targets %u held %zu\n", s == &cur ? "cur" : "prev", s->draws.size(), stale, first, pal, target, s->held.size());
		}
#endif
	// this picture is the next one's past
	m_now ^= 1;
	m_scene[m_now].Clear();
	Give(m_scene[m_now]);
	seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
	static float longest = 0, total = 0;
	static u32 scenes = 0, drawn = 0, cuts = 0;
	static double part = 0;
	scenes++, drawn += ok, cuts += m_cut, total += seconds, longest = std::max(longest, seconds), part += vertices ? static_cast<double>(found) / vertices : 0;
	if (scenes == (std::getenv("AB_FG_DUMP") ? 20u : 1800u))
	{
		std::fprintf(stderr, "[between] %u scenes, %u with pictures between, %u cuts; %.0f%% of the vertices found again; %.2f ms each, %.2f at most\n", scenes, drawn, cuts,
			part / scenes * 100, total / scenes * 1000, longest * 1000);
		scenes = drawn = cuts = 0, total = longest = 0, part = 0;
	}
	return ok;
}
