// The game's triangles, kept from one picture to the next, and drawn again at the moments between the two.
// Part of ProjectAlteredBeast-PS5-Builder. SPDX-License-Identifier: GPL-3.0-or-later
//
// A picture between two pictures of the game needs no guess about what moved: every vertex of the new picture is found in the one before by its
// texture coordinates, which do not change, and what was not in the old picture gets its place from the camera's own movement, worked out from
// the vertices that were. The scene is then drawn again with every vertex on its way, by the renderer that draws the game itself.
#pragma once

#include "GS/Renderers/Common/GSDevice.h"
#include "GS/Renderers/Common/GSVertex.h"

#include <vector>

class AbScene
{
public:
	static constexpr int MOST = 5; // pictures between two

	// a draw of the scene, before the device gets it
	void Record(const GSHWDrawConfig& conf, u32 key, bool textured, u32 ofx, u32 ofy, bool self, bool effect);
	bool Recording() const { return !m_scene[m_now].draws.empty(); }
	// the scene is complete: `times` are the moments wanted, 0 the picture before, 1 this one. Draws them; false when there is nothing to go by.
	bool Finish(const std::vector<float>& times);
	bool IsCut() const { return m_cut; } // the two pictures have nothing in common
	GSTexture* Picture(size_t i) const { return m_rt[i]; }

	// a texture the renderer is done with: true when a kept draw may still need it (it is given back later)
	bool Hold(GSTexture* t);
	void Forget(); // everything, textures given back
	void Free();   // and the pictures: before the device goes

	float seconds = 0; // what the last Finish took of the processor
	u32 found = 0, vertices = 0;

private:
	struct Draw { GSHWDrawConfig conf; u32 v0, nv, i0, ni, key; bool textured, self, effect, flat = false; u32 rev = 0, pal = 0; };
	struct Point { float x, y, w, s, t; }; // x and y in the console's pixels
	struct Far { float x, y, w; };         // the same before the division by w, which may be zero or less: behind the camera
	struct Place { u64 key; u32 first, count; };
	struct Scene
	{
		std::vector<Draw> draws;
		std::vector<GSVertex> verts;
		std::vector<u16> indices;
		std::vector<Point> points;
		std::vector<u32> keys; // by vertex
		std::vector<u64> runs; // by vertex: how it and the ones after it look
		std::vector<Place> table; // of runs: the first vertex that starts so, and how many do
		std::vector<u32> next;
		std::vector<GSTexture*> held;
		u32 ofx = 0, ofy = 0, clear = 0;
		double za = 0, zb = 0; // depth = za + zb / w
		void Clear();
	};
	void Points(Scene& s);
	void Table(Scene& s);
	static const Place* Find(const Scene& s, u64 key);
	bool Outside(const Far& p) const { return !(p.w >= m_near) || p.x < -kGuard * p.w || p.x > kGuard * p.w || p.y < -kGuard * p.w || p.y > kGuard * p.w; }
	void Put(const Scene& s, const Far& p, bool textured, float sq, float tq, GSVertex& out) const;
	void Cut(const Scene& s, const Draw& d, const std::vector<Far>& at); // the triangles that reach out of what can be written down
	static constexpr float kGuard = 1700; // pixels: the console's numbers end at some 1800
	bool Match(Scene& cur, Scene& prev);
	bool Camera(const Scene& cur, const Scene& prev, const std::vector<std::pair<u32, u32>>& same);
	void Give(Scene& s);
	bool Replay(Scene& cur, Scene& prev, float t, GSTexture* rt, GSTexture* ds);

	Scene m_scene[2];
	int m_now = 0;
	bool m_cut = false, m_camera = false, m_giving = false;
	double m_to_prev[3][4] = {}, m_to_cur[3][4] = {}; // of (x w, y w, w, 1)
	std::vector<Far> m_was;      // where each vertex of the new picture was
	std::vector<Far> m_is;       // where it is
	std::vector<Far> m_will;     // where the old picture's vertices would be now, for the camera alone
	std::vector<Far> m_at;       // at the moment being drawn
	std::vector<u8> m_found;
	std::vector<u32> m_from;     // the old picture's vertex it was
	std::vector<u8> m_out;
	std::vector<u8> m_gone;      // by index of the old picture, thirds: a triangle that left the screen
	std::vector<GSVertex> m_all;
	float m_near = 1e-3f;
	std::vector<GSVertex> m_v;
	std::vector<u16> m_i;
	GSTexture* m_rt[MOST] = {};
	GSTexture* m_ds = nullptr;
	GSTexture* m_copy = nullptr; // the picture so far, for what is drawn with it
	int m_idle = 0;
};

extern AbScene g_ab_scene;
