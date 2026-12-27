// Triangles that share an edge must agree about a ray through it. Fused multiply-adds (the
// default on ARM) round the two sides differently, and light leaks through the seam.
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#elif defined(__GNUC__)
#pragma GCC optimize("fp-contract=off")
#endif

#include "EmissionBakeCore.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <array>
#include <limits>
#include <random>
#include <thread>

namespace emission {

std::vector<EmissivePatch> BuildEmissivePatches(const std::vector<Triangle>& triangles)
{
	// Match shared edges by position so UV seams don't split a panel.
	using Point = std::array<double,3>;
	using Edge = std::pair<Point,Point>;
	std::map<Edge,std::vector<int>> edges;
	std::vector<Vec3> normals(triangles.size());
	std::vector<double> areas(triangles.size());
	auto edge = [](const Triangle& t, int k) {
		Vec3 a = t.p[k], b = t.p[(k+1)%3];
		Edge e{{a.x,a.y,a.z}, {b.x,b.y,b.z}};
		if (e.second < e.first) std::swap(e.first, e.second);
		return e;
	};
	for (size_t i = 0; i < triangles.size(); ++i)
	{
		const auto& t = triangles[i];
		if (t.role != Role::Emissive || !(t.strength >= 0 && t.strength <= 65504)) continue;
		Vec3 n = Cross(t.p[2]-t.p[0], t.p[1]-t.p[0]);
		double area = 0.5 * std::sqrt(Dot(n,n));
		if (!(area > 1e-12)) continue;
		areas[i] = area;
		normals[i] = Unit(Dot(n,t.outward) < 0 ? n * -1 : n);
		for (int k = 0; k < 3; ++k) edges[edge(t,k)].push_back((int)i);
	}
	std::vector<EmissivePatch> result;
	std::vector<bool> seen(triangles.size());
	for (size_t i = 0; i < triangles.size(); ++i)
	{
		if (seen[i] || !areas[i]) continue;
		const auto& first = triangles[i];
		EmissivePatch patch;
		patch.subMesh = first.subMesh;
		patch.normal = normals[i];
		// A bent strip must not turn into a box enclosing the entire building.
		std::vector<int> queue{(int)i};
		seen[i] = true;
		double largest = 0;
		for (size_t j = 0; j < queue.size(); ++j)
		{
			int id = queue[j];
			const auto& t = triangles[id];
			patch.faces.push_back(t.index);
			patch.weightedArea += areas[id] * t.strength;
			if (areas[id] > largest)
			{
				largest = areas[id];
				Vec3 side = t.p[1]-t.p[0];
				for (int k = 1; k < 3; ++k)
				{
					Vec3 v = t.p[(k+1)%3]-t.p[k];
					if (Dot(v,v) < Dot(side,side)) side = v;
				}
				patch.y = Unit(Cross(patch.normal,side));
				patch.x = Cross(patch.y,patch.normal);
			}
			for (int k = 0; k < 3; ++k)
				for (int other : edges.at(edge(t,k)))
					if (!seen[other] && triangles[other].subMesh == patch.subMesh &&
						Dot(normals[other],patch.normal) > 0.995)
					{
						seen[other] = true;
						queue.push_back(other);
					}
		}
		std::sort(patch.faces.begin(),patch.faces.end());
		Vec3 axes[] = {patch.x,patch.y,patch.normal};
		for (int k = 0; k < 3; ++k)
		{
			double lo = 1e30, hi = -1e30;
			for (int id : queue)
				for (const Vec3& p : triangles[id].p)
				{
					double d = Dot(p,axes[k]);
					lo = std::min(lo,d);
					hi = std::max(hi,d);
				}
			patch.center = patch.center + axes[k]*((lo+hi)*0.5);
			patch.size[k] = hi-lo+0.002;
		}
		result.push_back(std::move(patch));
	}
	return result;
}

Image4 FaceStrengthMap(const EmissivePatch& patch, const Triangle* submesh)
{
	// A cropped primitive-ID range. R is the face strength, G of the first
	// texel stores sqrt(weighted area) for the analytic light estimate.
	Image4 image;
	if (patch.faces.empty()) return image;
	int base = patch.faces.front();
	int count = patch.faces.back()-base+1;
	image.w = std::min(count,256);
	image.h = (count+image.w-1)/image.w;
	image.rgba.assign(size_t(image.w)*image.h*4, 0);
	for (int face : patch.faces)
		image.rgba[size_t(face-base)*4] = submesh[face].strength;
	image.rgba[1] = (float)std::sqrt(patch.weightedArea);
	return image;
}


namespace {

const double kPi = 3.14159265358979323846;
const double kMinT = 1e-5;
// Work is cut into a fixed number of slices, each with its own generator and
// accumulation buffer, merged in order: the output does not depend on how many
// threads ran it.
const int kSlices = 16;

double MaxComp(const Vec3& v) { return std::max(v.x, std::max(v.y, v.z)); }

// Row vector times matrix, and times its transpose.
Vec3 LightToModel(const Vec3& d, const double m[3][3])
{
	return Vec3(d.x * m[0][0] + d.y * m[1][0] + d.z * m[2][0],
				d.x * m[0][1] + d.y * m[1][1] + d.z * m[2][1],
				d.x * m[0][2] + d.y * m[1][2] + d.z * m[2][2]);
}
Vec3 ModelToLight(const Vec3& d, const double m[3][3])
{
	return Vec3(d.x * m[0][0] + d.y * m[0][1] + d.z * m[0][2],
				d.x * m[1][0] + d.y * m[1][1] + d.z * m[1][2],
				d.x * m[2][0] + d.y * m[2][1] + d.z * m[2][2]);
}

struct Rng
{
	// The std distributions differ between standard libraries; these do not,
	// so a bake gives the same bytes everywhere.
	std::mt19937_64 gen;
	explicit Rng(uint64_t seed) : gen(seed) {}
	double U() { return (gen() >> 11) * (1.0 / 9007199254740992.0); }
	double N() { return std::sqrt(-2 * std::log(1 - U())) * std::cos(2 * kPi * U()); }
};

template <class F>
void RunSlices(F&& aFunc)
{
	std::atomic<int> next(0);
	auto worker = [&]() {
		for (int i = next++; i < kSlices; i = next++)
			aFunc(i);
	};
	unsigned n = std::max(1u, std::min((unsigned)kSlices, std::thread::hardware_concurrency()));
	std::vector<std::thread> vThreads;
	for (unsigned i = 1; i < n; ++i)
		vThreads.emplace_back(worker);
	worker();
	for (auto& t : vThreads)
		t.join();
}

// A ray refracted through the cover sheet it met.
struct Crossing
{
	enum Result { Missed, Blocked, Through } result = Missed;
	Vec3 pos, out, normal, rgb;
	int tri = -1;    // the triangle crossed
	double u = 0, v = 0; // its UV at the crossing
};

Crossing CrossSheet(const Scene& s, const BakeParams& a, const Vec3& o, const Vec3& ray, Rng& rng)
{
	Crossing c;
	double t, bu, bv;
	int id = s.NearestHit(o, ray, t, bu, bv);
	if (id < 0)
		return c;
	c.result = Crossing::Blocked;

	const Triangle& tri = s.Triangles()[id];
	const Material* pMat = tri.material >= 0 && tri.material < (int)s.materials.size() ? &s.materials[tri.material] : nullptr;
	double u = tri.uv[0][0] + (tri.uv[1][0] - tri.uv[0][0]) * bu + (tri.uv[2][0] - tri.uv[0][0]) * bv;
	double v = tri.uv[0][1] + (tri.uv[1][1] - tri.uv[0][1]) * bu + (tri.uv[2][1] - tri.uv[0][1]) * bv;

	if (tri.role == Role::Occluder)
		return c;
	if (tri.role == Role::IllumMask)
	{
		if (pMat == nullptr || pMat->illum == nullptr || MaxComp(pMat->illum->Sample(u, v)) <= tri.threshold)
			return c;
	}

	Vec3 e1 = tri.p[1] - tri.p[0], e2 = tri.p[2] - tri.p[0];
	Vec3 n = Unit(Cross(e1, e2));
	if (Dot(n, ray) < 0)
		n = n * -1.0;

	Vec3 inside;
	double fTrans = Refract(ray, n, 1.0 / a.ior, inside);

	Vec3 outer = n;
	if (pMat && pMat->normal)
	{
		Vec3 geometric, tangent, bitangent;
		if (TriangleFrame(tri, geometric, tangent, bitangent) == false)
			tangent = bitangent = Vec3();
		Vec3 texel = pMat->normal->Sample(u, v);
		double x = (texel.x * 2 - 1) * a.normalStrength, y = (texel.y * 2 - 1) * a.normalStrength;
		outer = Unit(n * std::sqrt(std::max(1 - (x * x + y * y), 0.0)) + tangent * x + bitangent * y);
	}
	if (a.roughness > 0)
		outer = Unit(outer + Vec3(rng.N(), rng.N(), rng.N()) * a.roughness);

	Vec3 out;
	double fTrans2 = Refract(inside, outer, a.ior, out);
	Vec3 rgb = a.tint * (fTrans * fTrans2);
	if (pMat && pMat->transmission)
		rgb = rgb * pMat->transmission->Sample(u, v);
	if (Dot(out, n) <= 0 || MaxComp(rgb) <= 0)
		return c;

	c.result = Crossing::Through;
	c.pos = o + ray * t;
	c.out = out;
	c.normal = n;
	c.rgb = rgb;
	c.tri = id;
	c.u = u;
	c.v = v;
	return c;
}

bool Hits(const Scene& s, const Vec3& o, const Vec3& d)
{
	double t, u, v;
	return s.NearestHit(o, d, t, u, v) >= 0;
}

void BuildMips(std::vector<Image>& avChain)
{
	while (std::max(avChain.back().w, avChain.back().h) > 1)
		avChain.push_back(Downsample(avChain.back()));
}

double Mean(const Image& a)
{
	double f = 0;
	for (float x : a.rgb)
		f += x;
	return a.rgb.empty() ? 0 : f / a.rgb.size();
}

//////////////////////////////////////////////////////////////////////////

// A point of the emitter that sends light along d, as an offset from its
// centre. Both are in light space; the Disk shape is sampled by the caller.
static Vec3 EmitterOffset(const BakeParams& a, const Vec3& d, Rng& rng)
{
	const double u1 = rng.U(), u2 = rng.U();
	switch (a.shape)
	{
	case EmitterShape::Sphere:
	{
		// What a sphere shows toward d: the disk across that direction.
		if (a.radius <= 0)
			return Vec3();
		int lMin = std::fabs(d.x) <= std::fabs(d.y) ? (std::fabs(d.x) <= std::fabs(d.z) ? 0 : 2) : (std::fabs(d.y) <= std::fabs(d.z) ? 1 : 2);
		Vec3 e;
		e[lMin] = 1;
		Vec3 t = Unit(Cross(d, e)), b = Cross(Unit(d), t);
		double angle = u1 * 2 * kPi, rad = a.radius * std::sqrt(u2);
		return (t * std::cos(angle) + b * std::sin(angle)) * rad;
	}
	case EmitterShape::Rect:
		return Vec3(0, (u1 - 0.5) * a.emitterSize.y, (u2 - 0.5) * a.emitterSize.z);
	case EmitterShape::Ellipse:
	{
		double angle = u1 * 2 * kPi, rad = 0.5 * std::sqrt(u2);
		return Vec3(0, std::cos(angle) * rad * a.emitterSize.y, std::sin(angle) * rad * a.emitterSize.z);
	}
	case EmitterShape::Box:
	{
		// The faces turned toward d, each by the area it shows.
		const Vec3 h = a.emitterSize * 0.5;
		double w[3] = { h.y * h.z * std::fabs(d.x), h.x * h.z * std::fabs(d.y), h.x * h.y * std::fabs(d.z) };
		double pick = rng.U() * (w[0] + w[1] + w[2]);
		int lAxis = pick < w[0] ? 0 : (pick < w[0] + w[1] ? 1 : 2);
		Vec3 p;
		p[lAxis] = d[lAxis] < 0 ? -h[lAxis] : h[lAxis];
		p[(lAxis + 1) % 3] = (u1 * 2 - 1) * h[(lAxis + 1) % 3];
		p[(lAxis + 2) % 3] = (u2 * 2 - 1) * h[(lAxis + 2) % 3];
		return p;
	}
	default:
		return Vec3();
	}
}

// Cube of what leaves the fixture per direction, size^2*6 texels of RGB.
// aFrame: the axes of the cube, laid out as BakeParams::map.
std::vector<double> BakeCube(const Scene& s, const BakeParams& a, const double aFrame[3][3])
{
	const int size = a.size, n = size * a.samples;
	const size_t lTexels = (size_t)6 * size * size;
	Vec3 normal = Unit(a.axis);
	int lMin = std::fabs(normal.x) <= std::fabs(normal.y) ? (std::fabs(normal.x) <= std::fabs(normal.z) ? 0 : 2)
														   : (std::fabs(normal.y) <= std::fabs(normal.z) ? 1 : 2);
	Vec3 e;
	e[lMin] = 1;
	Vec3 tangent = Unit(Cross(normal, e));
	Vec3 bitangent = Cross(normal, tangent);

	// Stratified directions per texel, weighted by the cube projection's
	// solid-angle Jacobian. Divide by the same unfiltered distribution.
	std::vector<std::vector<double>> vSum(kSlices), vWeight(kSlices);
	const int lRows = 6 * n;
	RunSlices([&](int slice) {
		std::vector<double>& sum = vSum[slice];
		std::vector<double>& weight = vWeight[slice];
		sum.assign(lTexels * 3, 0);
		weight.assign(lTexels, 0);
		Rng rng(0x9E3779B97F4A7C15ull * (slice + 1));
		for (int r = slice; r < lRows; r += kSlices)
		{
			int face = r / n, row = r % n;
			for (int col = 0; col < n; ++col)
			{
				Vec3 d = FaceDir(face, col, row, n);
				double m = std::max(std::fabs(d.x), std::max(std::fabs(d.y), std::fabs(d.z)));
				double omega = m * m * m;
				weight[CubeIndex(d, size)] += omega;

				Vec3 o;
				if (a.shape == EmitterShape::Disk)
				{
					double angle = rng.U() * 2 * kPi, rad = a.radius * std::sqrt(rng.U());
					o = a.origin + (tangent * std::cos(angle) + bitangent * std::sin(angle)) * rad;
				}
				else
					o = a.origin + LightToModel(EmitterOffset(a, d, rng), a.map);
				Vec3 ray = LightToModel(d, a.map);

				Vec3 out, rgb;
				if (a.subMesh >= 0)
				{
					// One submesh's share: through as many sheets as the glass
					// bake follows, the last of them on that submesh.
					Crossing last;
					rgb = Vec3(1, 1, 1);
					out = ray;
					for (int layer = 0; layer < std::max(a.layers, 1); ++layer)
					{
						Crossing c = CrossSheet(s, a, o, out, rng);
						if (c.result != Crossing::Through)
							break;
						rgb = rgb * c.rgb;
						last = c;
						o = c.pos;
						out = c.out;
					}
					if (last.tri < 0 || s.Triangles()[last.tri].subMesh != a.subMesh || Hits(s, o, out))
						continue;
					size_t i = (size_t)CubeIndex(ModelToLight(out, aFrame), size) * 3;
					sum[i] += rgb.x * omega;
					sum[i + 1] += rgb.y * omega;
					sum[i + 2] += rgb.z * omega;
					continue;
				}

				Crossing c = CrossSheet(s, a, o, ray, rng);
				if (c.result == Crossing::Through)
				{
					// External cage bars can still block the redirected ray.
					if (Hits(s, c.pos, c.out))
						continue;
					out = c.out;
					rgb = c.rgb;
				}
				else if (c.result == Crossing::Missed && a.passOnMiss)
				{
					out = ray;
					rgb = Vec3(1, 1, 1);
				}
				else
					continue;

				size_t i = (size_t)CubeIndex(ModelToLight(out, aFrame), size) * 3;
				sum[i] += rgb.x * omega;
				sum[i + 1] += rgb.y * omega;
				sum[i + 2] += rgb.z * omega;
			}
		}
	});

	std::vector<double> vOut(lTexels * 3, 0), vW(lTexels, 0);
	for (int i = 0; i < kSlices; ++i)
	{
		for (size_t j = 0; j < vOut.size(); ++j)
			vOut[j] += vSum[i][j];
		for (size_t j = 0; j < vW.size(); ++j)
			vW[j] += vWeight[i][j];
	}
	for (size_t j = 0; j < vOut.size(); ++j)
		vOut[j] = std::min(std::max(vOut[j] / vW[j / 3], 0.0), 1.0);
	return vOut;
}

//////////////////////////////////////////////////////////////////////////

// Lambertian emission from a tube along X.
void TubeRay(const BakeParams& a, Rng& rng, Vec3& aOrigin, Vec3& aDir)
{
	auto about = [&](const Vec3& n, const Vec3& t, const Vec3& b) {
		double r = std::sqrt(rng.U()), ang = rng.U() * 2 * kPi;
		return n * std::sqrt(1 - r * r) + t * (r * std::cos(ang)) + b * (r * std::sin(ang));
	};
	const Vec3 axis(1, 0, 0), y(0, 1, 0), z(0, 0, 1);
	double x = (rng.U() - 0.5) * a.tubeLength;
	if (a.radius <= 0)
	{
		// A line source radiates equally all round.
		aOrigin = axis * x;
		aDir = Unit(Vec3(rng.N(), rng.N(), rng.N()));
		return;
	}
	// Share rays by area: side 2 pi r L, two discs 2 pi r^2.
	if (a.emitEnds && rng.U() < a.radius / (a.radius + a.tubeLength))
	{
		double sign = rng.U() < 0.5 ? -1 : 1;
		double r = a.radius * std::sqrt(rng.U()), ang = rng.U() * 2 * kPi;
		aOrigin = axis * (sign * a.tubeLength / 2) + (y * std::cos(ang) + z * std::sin(ang)) * r;
		aDir = about(axis * sign, y, z);
		return;
	}
	double ang = rng.U() * 2 * kPi;
	Vec3 n(0, std::cos(ang), std::sin(ang));
	aOrigin = axis * x + n * a.radius;
	aDir = about(n, axis, Cross(n, axis));
}

// Each texel is the light reaching a capsule `receiverDistance` around the
// tube, divided by what the bare tube sends there, so the map only carries
// what the fixture changes.
Image BakeTube(const Scene& s, const BakeParams& a)
{
	const int width = a.size, height = a.size * 4;
	const double length = a.tubeLength, reach = a.receiverDistance;
	const size_t lTexels = (size_t)width * height;

	auto texel = [&](const Vec3& p) {
		double u, v;
		TubeProfileUV(p, length, u, v);
		int col = std::min(std::max((int)(u * width), 0), width - 1);
		int row = (((int)(v * height)) % height + height) % height;
		return (size_t)row * width + col;
	};

	std::vector<std::vector<double>> vLit(kSlices), vBare(kSlices);
	const size_t lTotal = lTexels * a.samples * a.samples * 4;
	RunSlices([&](int slice) {
		std::vector<double>& lit = vLit[slice];
		std::vector<double>& bare = vBare[slice];
		lit.assign(lTexels * 3, 0);
		bare.assign(lTexels, 0);
		Rng rng(0xD1B54A32D192ED03ull * (slice + 1));
		auto land = [&](const Vec3& pModel, const Vec3& dModel, const Vec3& rgb) {
			Vec3 q;
			if (CapsuleExit(ModelToLight(pModel - a.origin, a.map), ModelToLight(dModel, a.map), length, reach, q) == false)
				return;
			size_t i = texel(q) * 3;
			lit[i] += rgb.x;
			lit[i + 1] += rgb.y;
			lit[i + 2] += rgb.z;
		};
		for (size_t r = slice; r < lTotal; r += kSlices)
		{
			Vec3 o, d, q;
			TubeRay(a, rng, o, d);
			if (CapsuleExit(o, d, length, reach, q))
				bare[texel(q)] += 1;

			// Light-local rays into model space for the mesh, and back to land.
			Vec3 p = a.origin + LightToModel(o, a.map), ray = LightToModel(d, a.map), rgb(1, 1, 1);
			for (int layer = 0; layer <= a.layers; ++layer)
			{
				if (layer == a.layers)
				{
					// Still inside the fixture after the last sheet: blocked,
					// unless nothing is in the way.
					if (Hits(s, p, ray) == false)
						land(p, ray, rgb);
					break;
				}
				Crossing c = CrossSheet(s, a, p, ray, rng);
				if (c.result == Crossing::Missed)
				{
					// A ray that meets nothing has left the fixture.
					land(p, ray, rgb);
					break;
				}
				if (c.result == Crossing::Blocked)
					break;
				p = c.pos;
				ray = c.out;
				rgb = rgb * c.rgb;
			}
		}
	});

	std::vector<double> vSumLit(lTexels * 3, 0), vSumBare(lTexels, 0);
	for (int i = 0; i < kSlices; ++i)
	{
		for (size_t j = 0; j < vSumLit.size(); ++j)
			vSumLit[j] += vLit[i][j];
		for (size_t j = 0; j < vSumBare.size(); ++j)
			vSumBare[j] += vBare[i][j];
	}

	Image img;
	img.w = width;
	img.h = height;
	img.rgb.assign(lTexels * 3, 0);
	std::vector<char> vValid(lTexels);
	for (size_t j = 0; j < lTexels; ++j)
	{
		vValid[j] = vSumBare[j] >= 8;
		if (vValid[j])
			for (int k = 0; k < 3; ++k)
				img.rgb[j * 3 + k] = (float)std::min(std::max(vSumLit[j * 3 + k] / vSumBare[j], 0.0), 1.0);
	}
	// The bare tube sends too little toward its own axis to measure there:
	// carry the nearest measured column outward to the poles.
	auto fill = [&](int col, int inner) {
		for (int row = 0; row < height; ++row)
		{
			size_t i = (size_t)row * width + col, j = (size_t)row * width + inner;
			if (vValid[i] || vValid[j] == 0)
				continue;
			for (int k = 0; k < 3; ++k)
				img.rgb[i * 3 + k] = img.rgb[j * 3 + k];
			vValid[i] = 1;
		}
	};
	for (int col = width / 2 - 1; col >= 0; --col)
		fill(col, col + 1);
	for (int col = width / 2 + 1; col < width; ++col)
		fill(col, col - 1);
	return img;
}

//////////////////////////////////////////////////////////////////////////

// What one slice of rays left on a texel.
struct GlassTexelSum
{
	double rgb[3] = {};
	double w = 0;      // flux, RGB mean
	double dir[3] = {}; // w * exit direction, face frame
	double sq[6] = {};  // w * (xx, yy, zz, xy, xz, yz)
	int count = 0;
};

// Calls aFunc(bu, bv, share) at points spread evenly over a triangle; the
// shares add up to 1.
template <class F>
void OverTriangle(int n, F&& aFunc)
{
	const double share = 1.0 / ((double)n * n);
	for (int i = 0; i < n; ++i)
		for (int j = 0; j < n - i; ++j)
		{
			aFunc((i + 1.0 / 3) / n, (j + 1.0 / 3) / n, share);
			if (j < n - i - 1)
				aFunc((i + 2.0 / 3) / n, (j + 2.0 / 3) / n, share);
		}
}

bool BakeGlass(const Scene& s, const std::vector<BakeParams>& avEmitters, GlassResult& aResult)
{
	const BakeParams& a = avEmitters[0];
	const int size = a.size, n = size * a.samples;
	const size_t lTexels = (size_t)size * size;

	////////////////////////////////////////
	// World area of glass per texel, and where occluders lie.
	std::vector<double> vArea(lTexels, 0);
	std::vector<char> vOccluder(lTexels, 0);
	for (const Triangle& tri : s.Triangles())
	{
		if (a.subMesh >= 0 && tri.subMesh != a.subMesh)
			continue;
		const Vec3 e1 = tri.p[1] - tri.p[0], e2 = tri.p[2] - tri.p[0];
		const Vec3 cross = Cross(e1, e2);
		const double area = std::sqrt(Dot(cross, cross)) / 2;
		const double du[2] = { tri.uv[1][0] - tri.uv[0][0], tri.uv[1][1] - tri.uv[0][1] };
		const double dv[2] = { tri.uv[2][0] - tri.uv[0][0], tri.uv[2][1] - tri.uv[0][1] };
		const double texels = std::fabs(du[0] * dv[1] - du[1] * dv[0]) / 2 * size * size;
		const Material* pMat = tri.material >= 0 && tri.material < (int)s.materials.size() ? &s.materials[tri.material] : nullptr;
		auto isGlass = [&](double u, double v) {
			if (tri.role == Role::IllumMask)
				return pMat && pMat->illum && MaxComp(pMat->illum->Sample(u, v)) > tri.threshold;
			return tri.role == Role::Glass;
		};
		if (texels < 1e-9)
		{
			// No extent in UV: all of it lies on a line of texels.
			OverTriangle(8, [&](double bu, double bv, double share) {
				double u = tri.uv[0][0] + du[0] * bu + dv[0] * bv;
				double v = tri.uv[0][1] + du[1] * bu + dv[1] * bv;
				int i = GlassTexel(u, v, size);
				if (pMat && pMat->CutOut(u, v))
					return;
				if (isGlass(u, v))
					vArea[i] += area * share;
				else
					vOccluder[i] = 1;
			});
			continue;
		}

		// The triangle in texel space (x right, y down, as GlassTexel), cut
		// to each texel it touches: the exact share of its area there. A
		// lattice of points over the triangle beats against the texel grid
		// and leaves stripes in the glow.
		double px[3], py[3];
		for (int k = 0; k < 3; ++k)
		{
			px[k] = tri.uv[k][0] * size;
			py[k] = -tri.uv[k][1] * size;
		}
		const double fDet = (px[1] - px[0]) * (py[2] - py[0]) - (px[2] - px[0]) * (py[1] - py[0]);
		const long long x0 = (long long)std::floor(std::min(px[0], std::min(px[1], px[2])));
		const long long x1 = (long long)std::floor(std::max(px[0], std::max(px[1], px[2])));
		const long long y0 = (long long)std::floor(std::min(py[0], std::min(py[1], py[2])));
		const long long y1 = (long long)std::floor(std::max(py[0], std::max(py[1], py[2])));
		for (long long cy = y0; cy <= y1; ++cy)
			for (long long cx = x0; cx <= x1; ++cx)
			{
				// Sutherland-Hodgman against the four sides of the texel.
				double poly[2][10][2];
				int lCount = 3, lCur = 0;
				for (int k = 0; k < 3; ++k)
				{
					poly[0][k][0] = px[k];
					poly[0][k][1] = py[k];
				}
				for (int side = 0; side < 4 && lCount > 0; ++side)
				{
					const int axis = side >> 1;
					const double sign = (side & 1) ? -1.0 : 1.0;
					const double limit = sign * (double)((axis ? cy : cx) + (side & 1));
					int lOut = 0;
					for (int k = 0; k < lCount; ++k)
					{
						const double* a0 = poly[lCur][k];
						const double* a1 = poly[lCur][(k + 1) % lCount];
						const double d0 = sign * a0[axis] - limit, d1 = sign * a1[axis] - limit;
						if (d0 >= 0)
						{
							poly[lCur ^ 1][lOut][0] = a0[0];
							poly[lCur ^ 1][lOut][1] = a0[1];
							lOut++;
						}
						if ((d0 >= 0) != (d1 >= 0))
						{
							const double t = d0 / (d0 - d1);
							poly[lCur ^ 1][lOut][0] = a0[0] + (a1[0] - a0[0]) * t;
							poly[lCur ^ 1][lOut][1] = a0[1] + (a1[1] - a0[1]) * t;
							lOut++;
						}
					}
					lCount = lOut;
					lCur ^= 1;
				}
				if (lCount < 3)
					continue;
				double fCut = 0, fMidX = 0, fMidY = 0;
				for (int k = 0; k < lCount; ++k)
				{
					const double* a0 = poly[lCur][k];
					const double* a1 = poly[lCur][(k + 1) % lCount];
					fCut += a0[0] * a1[1] - a1[0] * a0[1];
					fMidX += a0[0];
					fMidY += a0[1];
				}
				fCut = std::fabs(fCut) / 2;
				if (fCut <= 0)
					continue;
				const size_t i = (size_t)(((cy % size) + size) % size) * size + (size_t)(((cx % size) + size) % size);

				// The share of that piece which is glass: points of the texel
				// that lie in the triangle, or the middle of the piece when
				// it is too thin to hold one.
				int lInside = 0, lGlass = 0, lCut = 0;
				if (tri.role == Role::IllumMask || (pMat && pMat->alpha))
				{
					const int kGrid = 8;
					for (int gy = 0; gy < kGrid; ++gy)
						for (int gx = 0; gx < kGrid; ++gx)
						{
							const double x = cx + (gx + 0.5) / kGrid, y = cy + (gy + 0.5) / kGrid;
							const double b1 = ((x - px[0]) * (py[2] - py[0]) - (px[2] - px[0]) * (y - py[0])) / fDet;
							const double b2 = ((px[1] - px[0]) * (y - py[0]) - (x - px[0]) * (py[1] - py[0])) / fDet;
							if (b1 < 0 || b2 < 0 || b1 + b2 > 1)
								continue;
							lInside++;
							if (pMat && pMat->CutOut(x / size, -y / size))
								lCut++;
							else
								lGlass += isGlass(x / size, -y / size) ? 1 : 0;
						}
				}
				if (lInside == 0)
				{
					lInside = 1;
					const double u = fMidX / lCount / size, v = -fMidY / lCount / size;
					lCut = pMat && pMat->CutOut(u, v) ? 1 : 0;
					lGlass = lCut == 0 && isGlass(u, v) ? 1 : 0;
				}
				if (lGlass > 0)
					vArea[i] += area * (fCut / (std::fabs(fDet) / 2)) * lGlass / lInside;
				if (lGlass + lCut < lInside)
					vOccluder[i] = 1;
			}
	}

	////////////////////////////////////////
	// Rays from the emitter, left on the last glass each one crosses. What it
	// meets after that is not looked at: at run time the receiver's ray meets
	// that surface first.
	const int lRows = 6 * n;
	const size_t lTubeRays = (size_t)lRows * n;
	std::vector<std::vector<GlassTexelSum>> vSlices(kSlices);
	RunSlices([&](int slice) {
		std::vector<GlassTexelSum>& sum = vSlices[slice];
		sum.assign(lTexels, GlassTexelSum());
		// Emitters add up on the texels before the lobe is fitted to them. Each
		// starts from the same seed, so the parts are what it gives alone.
		for (const BakeParams& a : avEmitters)
		{
			const bool bTube = a.kind == ProfileKind::Tube;
			const double fSpotCos = std::cos(std::atan(std::tan(a.spotFov * kPi / 360) * std::max(a.aspect, 1.0)));
			Vec3 normal = Unit(a.axis);
			int lMin = std::fabs(normal.x) <= std::fabs(normal.y) ? (std::fabs(normal.x) <= std::fabs(normal.z) ? 0 : 2)
																   : (std::fabs(normal.y) <= std::fabs(normal.z) ? 1 : 2);
			Vec3 e;
			e[lMin] = 1;
			const Vec3 tangent = Unit(Cross(normal, e));
			const Vec3 bitangent = Cross(normal, tangent);

			Rng rng(0xA24BAED4963EE407ull * (slice + 1));
			auto follow = [&](Vec3 p, Vec3 ray, double flux) {
				Vec3 rgb = a.power;
				Crossing last;
				for (int layer = 0; layer < std::max(a.layers, 1); ++layer)
				{
					Crossing c = CrossSheet(s, a, p, ray, rng);
					if (c.result != Crossing::Through)
						break;
					rgb = rgb * c.rgb;
					last = c;
					p = c.pos;
					ray = c.out;
				}
				if (last.tri < 0 || (avEmitters[0].subMesh >= 0 && s.Triangles()[last.tri].subMesh != avEmitters[0].subMesh))
					return;
				Vec3 geometric, t, b;
				TriangleFrame(s.Triangles()[last.tri], geometric, t, b);
				const double d[3] = { Dot(last.out, t), Dot(last.out, b), Dot(last.out, last.normal) };
				const double w = flux * (rgb.x + rgb.y + rgb.z) / 3;
				GlassTexelSum& x = sum[GlassTexel(last.u, last.v, size)];
				for (int k = 0; k < 3; ++k)
				{
					x.rgb[k] += flux * rgb[k];
					x.dir[k] += w * d[k];
					x.sq[k] += w * d[k] * d[k];
				}
				x.sq[3] += w * d[0] * d[1];
				x.sq[4] += w * d[0] * d[2];
				x.sq[5] += w * d[1] * d[2];
				x.w += w;
				x.count++;
			};
			if (bTube)
			{
				for (size_t r = slice; r < lTubeRays; r += kSlices)
				{
					Vec3 o, d;
					TubeRay(a, rng, o, d);
					follow(a.origin + LightToModel(o, a.map), LightToModel(d, a.map), 4 * kPi / lTubeRays);
				}
				continue;
			}
			for (int r = slice; r < lRows; r += kSlices)
			{
				int face = r / n, row = r % n;
				for (int col = 0; col < n; ++col)
				{
					// Anywhere in its cell: rays through the cell centres land on
					// the glass in a grid that beats against the texels.
					const double jx = rng.U(), jy = rng.U();
					Vec3 d = FaceDir(face, col, row, n, jx, jy);
					if (a.kind == ProfileKind::Spot && -d.z < fSpotCos)
						continue;
					double m = std::max(std::fabs(d.x), std::max(std::fabs(d.y), std::fabs(d.z)));
					Vec3 o;
					if (a.shape == EmitterShape::Disk)
					{
						double angle = rng.U() * 2 * kPi, rad = a.radius * std::sqrt(rng.U());
						o = a.origin + (tangent * std::cos(angle) + bitangent * std::sin(angle)) * rad;
					}
					else
						o = a.origin + LightToModel(EmitterOffset(a, d, rng), a.map);
					// The solid angle of this sample of the cube face.
					follow(o, LightToModel(d, a.map), m * m * m * 4 / ((double)n * n));
				}
			}
		}
	});

	////////////////////////////////////////
	// Texels
	Image4& glow = aResult.glow;
	Image4& lobe = aResult.lobe;
	glow.w = glow.h = lobe.w = lobe.h = size;
	glow.rgba.assign(lTexels * 4, 0);
	lobe.rgba.assign(lTexels * 4, 0);
	std::vector<char> vFilled(lTexels, 0);
	for (size_t i = 0; i < lTexels; ++i)
	{
		GlassTexelSum x;
		for (int slice = 0; slice < kSlices; ++slice)
		{
			const GlassTexelSum& y = vSlices[slice][i];
			for (int k = 0; k < 3; ++k)
			{
				x.rgb[k] += y.rgb[k];
				x.dir[k] += y.dir[k];
			}
			for (int k = 0; k < 6; ++k)
				x.sq[k] += y.sq[k];
			x.w += y.w;
			x.count += y.count;
		}
		if (vArea[i] > 0 && vOccluder[i])
			aResult.mixedTexels++;
		if (vArea[i] <= 0)
			continue;
		vFilled[i] = 1;
		aResult.totalFlux += x.w;
		for (int k = 0; k < 3; ++k)
			glow.rgba[i * 4 + k] = (float)(x.rgb[k] / vArea[i]);
		glow.rgba[i * 4 + 3] = 1;

		Vec3 axis(0, 0, 1);
		int lCode = 0;
		double fShare = 0;
		const double fLen = std::sqrt(x.dir[0] * x.dir[0] + x.dir[1] * x.dir[1] + x.dir[2] * x.dir[2]);
		if (x.count >= 4 && x.w > 0 && fLen > 0)
		{
			axis = Vec3(x.dir[0], x.dir[1], x.dir[2]) * (1 / fLen);
			double fM2 = (x.sq[0] * axis.x * axis.x + x.sq[1] * axis.y * axis.y + x.sq[2] * axis.z * axis.z +
						  2 * (x.sq[3] * axis.x * axis.y + x.sq[4] * axis.x * axis.z + x.sq[5] * axis.y * axis.z)) / x.w;
			FitLobe(fLen / x.w, fM2, axis.z, lCode, fShare);
		}
		double u, v;
		OctEncode(axis, u, v);
		lobe.rgba[i * 4] = (float)u;
		lobe.rgba[i * 4 + 1] = (float)v;
		lobe.rgba[i * 4 + 2] = lCode / 255.0f;
		lobe.rgba[i * 4 + 3] = (float)fShare;
	}

	////////////////////////////////////////
	// Carry the glass into the texels beside it, so filtering at its edge
	// reads glass. Coverage stays 0 there.
	for (int pass = 0; pass < 4; ++pass)
	{
		std::vector<char> vNext = vFilled;
		for (int y = 0; y < size; ++y)
			for (int x = 0; x < size; ++x)
			{
				const size_t i = (size_t)y * size + x;
				if (vFilled[i])
					continue;
				float sum[7] = {};
				int lCount = 0;
				for (int dy = -1; dy <= 1; ++dy)
					for (int dx = -1; dx <= 1; ++dx)
					{
						const size_t j = (size_t)((y + dy + size) % size) * size + (x + dx + size) % size;
						if (vFilled[j] == 0)
							continue;
						for (int k = 0; k < 3; ++k)
							sum[k] += glow.rgba[j * 4 + k];
						for (int k = 0; k < 4; ++k)
							sum[3 + k] += lobe.rgba[j * 4 + k];
						lCount++;
					}
				if (lCount == 0)
					continue;
				for (int k = 0; k < 3; ++k)
					glow.rgba[i * 4 + k] = sum[k] / lCount;
				for (int k = 0; k < 4; ++k)
					lobe.rgba[i * 4 + k] = sum[3 + k] / lCount;
				vNext[i] = 1;
			}
		vFilled.swap(vNext);
	}
	return aResult.totalFlux > 0;
}

} // namespace

//////////////////////////////////////////////////////////////////////////

Vec3 Texture::Sample(double u, double v) const
{
	long long x = (long long)std::floor(u * w), y = (long long)std::floor(-v * h);
	x = ((x % w) + w) % w;
	y = ((y % h) + h) % h;
	const float* p = &rgb[((size_t)y * w + x) * 3];
	return Vec3(p[0], p[1], p[2]);
}

//////////////////////////////////////////////////////////////////////////

void Scene::Build(const std::vector<Triangle>& avTriangles)
{
	mvTris.clear();
	mvNodes.clear();
	for (const Triangle& t : avTriangles)
		if (t.role != Role::Ignore)
			mvTris.push_back(t);
	if (mvTris.empty() == false)
	{
		mvNodes.reserve(mvTris.size() * 2);
		BuildNode(0, (int)mvTris.size());
	}
}

int Scene::BuildNode(int first, int count)
{
	int lIdx = (int)mvNodes.size();
	mvNodes.emplace_back();
	Vec3 lo(1e300, 1e300, 1e300), hi(-1e300, -1e300, -1e300), clo = lo, chi = hi;
	for (int i = first; i < first + count; ++i)
	{
		Vec3 c;
		for (int k = 0; k < 3; ++k)
			for (int ax = 0; ax < 3; ++ax)
			{
				double x = mvTris[i].p[k][ax];
				lo[ax] = std::min(lo[ax], x);
				hi[ax] = std::max(hi[ax], x);
				c[ax] += x / 3;
			}
		for (int ax = 0; ax < 3; ++ax)
		{
			clo[ax] = std::min(clo[ax], c[ax]);
			chi[ax] = std::max(chi[ax], c[ax]);
		}
	}
	mvNodes[lIdx].lo = lo;
	mvNodes[lIdx].hi = hi;
	Vec3 ext = chi - clo;
	int ax = ext.x >= ext.y ? (ext.x >= ext.z ? 0 : 2) : (ext.y >= ext.z ? 1 : 2);
	if (count <= 4 || ext[ax] <= 0)
	{
		mvNodes[lIdx].first = first;
		mvNodes[lIdx].count = count;
		return lIdx;
	}
	int mid = first + count / 2;
	std::nth_element(mvTris.begin() + first, mvTris.begin() + mid, mvTris.begin() + first + count,
					 [ax](const Triangle& a, const Triangle& b) {
						 return a.p[0][ax] + a.p[1][ax] + a.p[2][ax] < b.p[0][ax] + b.p[1][ax] + b.p[2][ax];
					 });
	int l = BuildNode(first, mid - first);
	int r = BuildNode(mid, first + count - mid);
	mvNodes[lIdx].left = l;
	mvNodes[lIdx].right = r;
	return lIdx;
}

int Scene::NearestHit(const Vec3& o, const Vec3& d, double& t, double& u, double& v) const
{
	int lBest = -1;
	double fBest = std::numeric_limits<double>::infinity();
	if (mvNodes.empty())
		return -1;
	Vec3 inv(1.0 / d.x, 1.0 / d.y, 1.0 / d.z);
	int vStack[64], lTop = 0;
	vStack[lTop++] = 0;
	while (lTop > 0)
	{
		const Node& node = mvNodes[vStack[--lTop]];
		double t0 = 0, t1 = fBest;
		bool bMiss = false;
		for (int ax = 0; ax < 3 && !bMiss; ++ax)
		{
			if (d[ax] == 0)
			{
				bMiss = o[ax] < node.lo[ax] || o[ax] > node.hi[ax];
				continue;
			}
			double a = (node.lo[ax] - o[ax]) * inv[ax], b = (node.hi[ax] - o[ax]) * inv[ax];
			if (a > b)
				std::swap(a, b);
			t0 = std::max(t0, a);
			t1 = std::min(t1, b);
			bMiss = t0 > t1;
		}
		if (bMiss)
			continue;
		if (node.left >= 0)
		{
			if (lTop + 2 <= 64)
			{
				vStack[lTop++] = node.left;
				vStack[lTop++] = node.right;
			}
			continue;
		}
		for (int i = node.first; i < node.first + node.count; ++i)
		{
			const Triangle& tri = mvTris[i];
			Vec3 e1 = tri.p[1] - tri.p[0], e2 = tri.p[2] - tri.p[0];
			Vec3 p = Cross(d, e2);
			double det = Dot(p, e1);
			if (std::fabs(det) <= 1e-12)
				continue;
			double fInv = 1.0 / det;
			Vec3 t0v = o - tri.p[0];
			double bu = Dot(t0v, p) * fInv;
			Vec3 q = Cross(t0v, e1);
			double bv = Dot(d, q) * fInv;
			double bt = Dot(q, e2) * fInv;
			if (bu < 0 || bv < 0 || bu + bv > 1 || bt <= kMinT || bt >= fBest)
				continue;
			if (tri.material >= 0 && tri.material < (int)materials.size() && materials[tri.material].alpha)
			{
				const double tu = tri.uv[0][0] + (tri.uv[1][0] - tri.uv[0][0]) * bu + (tri.uv[2][0] - tri.uv[0][0]) * bv;
				const double tv = tri.uv[0][1] + (tri.uv[1][1] - tri.uv[0][1]) * bu + (tri.uv[2][1] - tri.uv[0][1]) * bv;
				if (materials[tri.material].CutOut(tu, tv))
					continue;
			}
			fBest = bt;
			lBest = i;
			u = bu;
			v = bv;
		}
	}
	t = fBest;
	return lBest;
}

//////////////////////////////////////////////////////////////////////////

Vec3 FaceDir(int alFace, int alCol, int alRow, int alN, double afX, double afY)
{
	// D3D / Vulkan cube face order and orientation (+X, -X, +Y, -Y, +Z, -Z); u right, v down.
	double u = (alCol + afX) / alN * 2 - 1, v = (alRow + afY) / alN * 2 - 1;
	switch (alFace)
	{
	case 0: return Unit(Vec3(1, -v, -u));
	case 1: return Unit(Vec3(-1, -v, u));
	case 2: return Unit(Vec3(u, 1, v));
	case 3: return Unit(Vec3(u, -1, -v));
	case 4: return Unit(Vec3(u, -v, 1));
	default: return Unit(Vec3(-u, -v, -1));
	}
}

int CubeIndex(const Vec3& d, int alSize)
{
	double ax = std::fabs(d.x), ay = std::fabs(d.y), az = std::fabs(d.z);
	int axis = ax >= ay ? (ax >= az ? 0 : 2) : (ay >= az ? 1 : 2);
	double major = d[axis];
	int face = axis * 2 + (major < 0 ? 1 : 0);
	double m = std::max(std::fabs(major), 1e-12);
	double x = d.x / m, y = d.y / m, z = d.z / m;
	const double us[6] = { -z, z, x, x, x, -x };
	const double vs[6] = { -y, -y, z, -z, -y, -y };
	int col = std::min(std::max((int)((us[face] + 1) * (alSize / 2.0)), 0), alSize - 1);
	int row = std::min(std::max((int)((vs[face] + 1) * (alSize / 2.0)), 0), alSize - 1);
	return (face * alSize + row) * alSize + col;
}

double Refract(const Vec3& aRay, const Vec3& aNormal, double afEta, Vec3& aOut)
{
	double c = std::min(std::max(Dot(aRay, aNormal), 0.0), 1.0);
	double k = 1 - afEta * afEta * (1 - c * c);
	double ct = std::sqrt(std::max(k, 0.0));
	double rs = (afEta * c - ct) / std::max(afEta * c + ct, 1e-12);
	double rp = (afEta * ct - c) / std::max(afEta * ct + c, 1e-12);
	aOut = aRay * afEta + aNormal * (ct - afEta * c);
	return k > 0 && c > 0 ? 1 - (rs * rs + rp * rp) / 2 : 0;
}

void TubeProfileUV(const Vec3& aLocal, double afLength, double& u, double& v)
{
	double rho = std::hypot(aLocal.y, aLocal.z);
	double over = std::fabs(aLocal.x) - afLength / 2;
	double end = (1 - std::atan2(std::max(over, 0.0), rho) / (kPi / 2)) / 8;
	double body = 1.0 / 8 + 3.0 / 4 * (afLength > 0 ? aLocal.x / afLength + 0.5 : 0.5);
	u = over > 0 ? (aLocal.x < 0 ? end : 1 - end) : body;
	v = rho > 0 ? std::atan2(aLocal.z, aLocal.y) / (2 * kPi) + 0.5 : 0.5;
}

bool CapsuleExit(const Vec3& p, const Vec3& d, double afLength, double afRadius, Vec3& aOut)
{
	auto sgn = [](double x) { return x > 0 ? 1.0 : x < 0 ? -1.0 : 0.0; };
	double h = afLength / 2;
	double a = d.y * d.y + d.z * d.z;
	double b = p.y * d.y + p.z * d.z;
	double c = p.y * p.y + p.z * p.z - afRadius * afRadius;
	double s = (-b + std::sqrt(b * b - a * c)) / a;
	double x = p.x + s * d.x;
	double fDist;
	if (std::isfinite(x) && std::fabs(x) <= h)
		fDist = s;
	else
	{
		// Otherwise the ray leaves through an end hemisphere.
		Vec3 q = p - Vec3((std::isfinite(x) ? sgn(x) : sgn(d.x)) * h, 0, 0);
		double qb = Dot(q, d);
		fDist = -qb + std::sqrt(qb * qb - Dot(q, q) + afRadius * afRadius);
	}
	aOut = p + d * fDist;
	return std::isfinite(aOut.x) && std::isfinite(aOut.y) && std::isfinite(aOut.z);
}

Image Downsample(const Image& aImage)
{
	// Halve each dimension that is still above one texel (non-square chains).
	int fw = std::min(aImage.w, 2), fh = std::min(aImage.h, 2);
	Image out;
	out.w = aImage.w / fw;
	out.h = aImage.h / fh;
	out.rgb.assign((size_t)out.w * out.h * 3, 0);
	for (int y = 0; y < out.h; ++y)
		for (int x = 0; x < out.w; ++x)
			for (int k = 0; k < 3; ++k)
			{
				float f = 0;
				for (int dy = 0; dy < fh; ++dy)
					for (int dx = 0; dx < fw; ++dx)
						f += aImage.rgb[((size_t)(y * fh + dy) * aImage.w + x * fw + dx) * 3 + k];
				out.rgb[((size_t)y * out.w + x) * 3 + k] = f / (fw * fh);
			}
	return out;
}

bool ParseAxisMap(const std::string& asText, double aMap[3][3])
{
	int lRow = 0, lUsed = 0;
	size_t i = 0;
	for (int r = 0; r < 3; ++r)
		for (int c = 0; c < 3; ++c)
			aMap[r][c] = 0;
	while (i <= asText.size() && lRow < 3)
	{
		size_t j = asText.find(',', i);
		if (j == std::string::npos)
			j = asText.size();
		double sign = 1;
		int axis = -1;
		for (size_t k = i; k < j; ++k)
		{
			char ch = asText[k];
			if (ch == '-') sign = -1;
			else if (ch == 'x' || ch == 'X') axis = 0;
			else if (ch == 'y' || ch == 'Y') axis = 1;
			else if (ch == 'z' || ch == 'Z') axis = 2;
			else if (ch != '+' && ch != ' ') return false;
		}
		if (axis < 0 || (lUsed & (1 << axis)))
			return false;
		lUsed |= 1 << axis;
		aMap[lRow++][axis] = sign;
		i = j + 1;
	}
	return lRow == 3 && i > asText.size();
}

//////////////////////////////////////////////////////////////////////////

bool TriangleFrame(const Triangle& aTri, Vec3& aNormal, Vec3& aTangent, Vec3& aBitangent)
{
	const Vec3 e1 = aTri.p[1] - aTri.p[0], e2 = aTri.p[2] - aTri.p[0];
	aNormal = Unit(Cross(e1, e2));
	const double du[2] = { aTri.uv[1][0] - aTri.uv[0][0], aTri.uv[1][1] - aTri.uv[0][1] };
	const double dv[2] = { aTri.uv[2][0] - aTri.uv[0][0], aTri.uv[2][1] - aTri.uv[0][1] };
	const double det = du[0] * dv[1] - du[1] * dv[0];
	if (det != 0)
	{
		const double sign = det > 0 ? 1 : -1;
		aTangent = Unit((e1 * dv[1] - e2 * du[1]) * sign);
		aBitangent = Unit((e2 * du[0] - e1 * dv[0]) * sign);
		aBitangent = Unit(aBitangent - aTangent * Dot(aTangent, aBitangent));
		return true;
	}
	Vec3 e;
	e[std::fabs(aNormal.x) <= std::fabs(aNormal.y) ? (std::fabs(aNormal.x) <= std::fabs(aNormal.z) ? 0 : 2)
													: (std::fabs(aNormal.y) <= std::fabs(aNormal.z) ? 1 : 2)] = 1;
	aTangent = Unit(Cross(aNormal, e));
	aBitangent = Cross(aNormal, aTangent);
	return false;
}

int GlassTexel(double u, double v, int alSize)
{
	// As Texture::Sample: V up, row 0 at the top.
	long long x = (long long)std::floor(u * alSize), y = (long long)std::floor(-v * alSize);
	x = ((x % alSize) + alSize) % alSize;
	y = ((y % alSize) + alSize) % alSize;
	return (int)(y * alSize + x);
}

void OctEncode(const Vec3& d, double& u, double& v)
{
	const double l = std::max(std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z), 1e-12);
	double x = d.x / l, y = d.y / l;
	if (d.z < 0)
	{
		const double ox = (1 - std::fabs(y)) * (x >= 0 ? 1 : -1), oy = (1 - std::fabs(x)) * (y >= 0 ? 1 : -1);
		x = ox;
		y = oy;
	}
	u = x * 0.5 + 0.5;
	v = y * 0.5 + 0.5;
}

Vec3 OctDecode(double u, double v)
{
	double x = u * 2 - 1, y = v * 2 - 1;
	const double z = 1 - std::fabs(x) - std::fabs(y);
	if (z < 0)
	{
		const double ox = (1 - std::fabs(y)) * (x >= 0 ? 1 : -1), oy = (1 - std::fabs(x)) * (y >= 0 ? 1 : -1);
		x = ox;
		y = oy;
	}
	return Unit(Vec3(x, y, z));
}

double DecodeSharpness(int alCode)
{
	return 0.5 * std::pow(2.0, std::min(std::max(alCode, 0), kSharpnessCodes - 1) * (13.0 / 255));
}

double LobeMeanCosine(double afKappa)
{
	return afKappa < 1e-3 ? afKappa / 3 : 1 / std::tanh(afKappa) - 1 / afKappa;
}

void FitLobe(double afM1, double afM2, double afAxisZ, int& alCode, double& afShare)
{
	// A cosine lobe about the normal, seen along the mean direction.
	const double z = std::max(afAxisZ, 0.0);
	const double fFlat1 = 2.0 / 3 * z, fFlat2 = (1 + z * z) / 4;
	alCode = 0;
	afShare = 0;
	if (afM1 <= fFlat1 + 1e-3)
		return;
	double fBest = 1e300;
	for (int code = 0; code < kSharpnessCodes; ++code)
	{
		const double k = DecodeSharpness(code), fMean = LobeMeanCosine(k);
		if (fMean < afM1)
			continue;
		const double fShare = (afM1 - fFlat1) / (fMean - fFlat1);
		const double fErr = std::fabs(fShare * (1 - 2 * fMean / k) + (1 - fShare) * fFlat2 - afM2);
		if (fErr < fBest)
		{
			fBest = fErr;
			alCode = code;
			afShare = fShare;
		}
	}
	if (fBest == 1e300)
	{
		// Tighter than the sharpest lobe the map holds.
		alCode = kSharpnessCodes - 1;
		afShare = 1;
	}
}

double GlassLobeRadiance(const Vec3& aAxis, int alCode, double afShare, const Vec3& aDir)
{
	if (aDir.z <= 0)
		return 0;
	const double k = DecodeSharpness(alCode);
	const double fLobe = k / (2 * kPi * (1 - std::exp(-2 * k))) * std::exp(k * (Dot(aAxis, aDir) - 1));
	return afShare * fLobe / (LobeMeanCosine(k) * std::max(aAxis.z, 0.1)) + (1 - afShare) / kPi;
}

static void Widen(const Vec3& p, const Vec3 aAxes[3], const Vec3& aOrigin, Vec3& aMin, Vec3& aMax)
{
	const Vec3 d = p - aOrigin;
	for (int k = 0; k < 3; ++k)
	{
		const double x = Dot(d, aAxes[k]);
		aMin[k] = std::min(aMin[k], x);
		aMax[k] = std::max(aMax[k], x);
	}
}

bool GlassBounds(const Scene& s, int aSize, const Vec3 aAxes[3], const Vec3& aOrigin, Vec3& aMin, Vec3& aMax, int aSubMesh)
{
	aMin = Vec3(1e30, 1e30, 1e30);
	aMax = Vec3(-1e30, -1e30, -1e30);
	bool bAny = false;
	for (const Triangle& tri : s.Triangles())
	{
		if (aSubMesh >= 0 && tri.subMesh != aSubMesh)
			continue;
		if (tri.role == Role::Glass)
		{
			for (int k = 0; k < 3; ++k)
				Widen(tri.p[k], aAxes, aOrigin, aMin, aMax);
			bAny = true;
			continue;
		}
		if (tri.role != Role::IllumMask)
			continue;
		const Material* pMat = tri.material >= 0 && tri.material < (int)s.materials.size() ? &s.materials[tri.material] : nullptr;
		if (pMat == nullptr || !pMat->illum)
			continue;
		const Vec3 e1 = tri.p[1] - tri.p[0], e2 = tri.p[2] - tri.p[0];
		const double du[2] = { tri.uv[1][0] - tri.uv[0][0], tri.uv[1][1] - tri.uv[0][1] };
		const double dv[2] = { tri.uv[2][0] - tri.uv[0][0], tri.uv[2][1] - tri.uv[0][1] };
		const double texels = std::fabs(du[0] * dv[1] - du[1] * dv[0]) / 2 * aSize * aSize;
		const int steps = (int)std::min(std::max(std::ceil(std::sqrt(2 * texels)) * 4, 2.0), 512.0);
		OverTriangle(steps, [&](double bu, double bv, double) {
			const double u = tri.uv[0][0] + du[0] * bu + dv[0] * bv;
			const double v = tri.uv[0][1] + du[1] * bu + dv[1] * bv;
			if (MaxComp(pMat->illum->Sample(u, v)) <= tri.threshold)
				return;
			Widen(tri.p[0] + e1 * bu + e2 * bv, aAxes, aOrigin, aMin, aMax);
			bAny = true;
		});
	}
	return bAny;
}

void EmitterBounds(const BakeParams& a, const Vec3 aAxes[3], const Vec3& aOrigin, Vec3& aMin, Vec3& aMax)
{
	// Half extents along the light's own axes.
	Vec3 h(a.radius, a.radius, a.radius);
	if (a.kind == ProfileKind::Tube)
		h.x += a.tubeLength * 0.5;
	else if (a.shape == EmitterShape::Rect || a.shape == EmitterShape::Ellipse)
		h = Vec3(0, a.emitterSize.y * 0.5, a.emitterSize.z * 0.5);
	else if (a.shape == EmitterShape::Box)
		h = a.emitterSize * 0.5;
	aMin = Vec3(1e30, 1e30, 1e30);
	aMax = Vec3(-1e30, -1e30, -1e30);
	for (int i = 0; i < 8; ++i)
		Widen(a.origin + LightToModel(Vec3((i & 1) ? h.x : -h.x, (i & 2) ? h.y : -h.y, (i & 4) ? h.z : -h.z), a.map),
			  aAxes, aOrigin, aMin, aMax);
}

bool BakeGlassEmission(const Scene& aScene, const BakeParams& aParams, GlassResult& aResult, std::string& asError)
{
	return BakeGlassEmission(aScene, std::vector<BakeParams>(1, aParams), aResult, asError);
}

bool BakeGlassEmission(const Scene& aScene, const std::vector<BakeParams>& avEmitters, GlassResult& aResult, std::string& asError)
{
	aResult = GlassResult();
	if (avEmitters.empty())
		return asError = "no emitter to bake", false;
	for (const BakeParams& a : avEmitters)
	{
		if (a.size < 1 || (a.size & (a.size - 1)) || a.size > 1024 || a.samples < 1)
			return asError = "size must be a power of two up to 1024 and samples must be positive", false;
		if (a.ior < 1 || a.roughness < 0 || a.radius < 0 || Dot(a.axis, a.axis) <= 0)
			return asError = "invalid IOR, roughness, emitter radius or axis", false;
		if (a.emitterSize.x < 0 || a.emitterSize.y < 0 || a.emitterSize.z < 0)
			return asError = "the emitter size cannot be negative", false;
		if (a.kind == ProfileKind::Tube && a.tubeLength <= 0)
			return asError = "a tube light needs a positive tube length", false;
		if (a.kind == ProfileKind::Spot && !(a.spotFov > 0 && a.spotFov < 180 && a.aspect > 0))
			return asError = "spot FOV must be in (0,180) with positive aspect", false;
		if (!(a.power.x >= 0 && a.power.y >= 0 && a.power.z >= 0))
			return asError = "the emitter power cannot be negative", false;
	}
	if (BakeGlass(aScene, avEmitters, aResult) == false)
		return asError = "no light reaches glass: check emitter origin, face roles and illumination threshold", false;
	return true;
}

//////////////////////////////////////////////////////////////////////////

std::vector<double> BakeCubeTexels(const Scene& aScene, const BakeParams& aParams)
{
	return BakeCube(aScene, aParams, aParams.map);
}

std::vector<double> BakeCubeTexels(const Scene& aScene, const std::vector<BakeParams>& avEmitters)
{
	std::vector<double> vSum;
	for (BakeParams a : avEmitters)
	{
		a.size = avEmitters[0].size;
		a.samples = avEmitters[0].samples;
		const std::vector<double> vCube = BakeCube(aScene, a, avEmitters[0].map);
		vSum.resize(vCube.size(), 0);
		for (size_t i = 0; i < vCube.size(); ++i)
			vSum[i] += vCube[i] * a.power[(int)(i % 3)];
	}
	return vSum;
}

static void CubeFaces(const std::vector<double>& avCube, int alSize, BakeResult& aResult)
{
	for (int face = 0; face < 6; ++face)
	{
		Image img;
		img.w = img.h = alSize;
		auto it = avCube.begin() + (size_t)face * alSize * alSize * 3;
		img.rgb.assign(it, it + (size_t)alSize * alSize * 3);
		aResult.faces.emplace_back(1, img);
	}
}

static void FinishProfile(BakeResult& aResult)
{
	for (auto& chain : aResult.faces)
	{
		aResult.faceMean.push_back(Mean(chain[0]));
		BuildMips(chain);
	}
}

bool BakeCubeProfile(const Scene& aScene, const std::vector<BakeParams>& avEmitters, BakeResult& aResult, std::string& asError)
{
	aResult = BakeResult();
	if (avEmitters.empty())
		return asError = "no emitter to bake", false;
	const std::vector<double> vCube = BakeCubeTexels(aScene, avEmitters);
	if (*std::max_element(vCube.begin(), vCube.end()) <= 0)
		return asError = "no transmitted rays: check emitter origin, face roles and illumination threshold", false;
	CubeFaces(vCube, avEmitters[0].size, aResult);
	FinishProfile(aResult);
	return true;
}

bool Bake(const Scene& aScene, const BakeParams& a, BakeResult& aResult, std::string& asError)
{
	aResult = BakeResult();
	if (a.size < 1 || (a.size & (a.size - 1)) || a.size > 1024 || a.samples < 1)
		return asError = "size must be a power of two up to 1024 and samples must be positive", false;
	if (a.ior < 1 || a.roughness < 0 || a.radius < 0 || Dot(a.axis, a.axis) <= 0)
		return asError = "invalid IOR, roughness, emitter radius or axis", false;
	if (a.emitterSize.x < 0 || a.emitterSize.y < 0 || a.emitterSize.z < 0)
		return asError = "the emitter size cannot be negative", false;

	if (a.kind == ProfileKind::Tube)
	{
		if (a.tubeLength <= 0 || a.layers < 1)
			return asError = "a tube profile needs a positive tube length and at least one layer", false;
		if (a.receiverDistance <= a.radius)
			return asError = "receiver distance must exceed the tube radius", false;
		aResult.faces.emplace_back(1, BakeTube(aScene, a));
		if (Mean(aResult.faces[0][0]) <= 0)
			return asError = "no transmitted rays: check tube centre, face roles and illumination threshold", false;
	}
	else
	{
		if (a.kind == ProfileKind::Spot && !(a.spotFov > 0 && a.spotFov < 180 && a.aspect > 0))
			return asError = "spot FOV must be in (0,180) with positive aspect", false;

		const int size = a.size;
		std::vector<double> vCube = BakeCube(aScene, a, a.map);
		if (*std::max_element(vCube.begin(), vCube.end()) <= 0)
			return asError = "no transmitted rays: check emitter origin, face roles and illumination threshold", false;

		if (a.kind == ProfileKind::Spot)
		{
			// SpotLight projects along local -Z; textureFix maps +Y to increasing V.
			Image img;
			img.w = img.h = size;
			img.rgb.assign((size_t)size * size * 3, 0);
			double fTan = std::tan(a.spotFov * kPi / 360);
			for (int row = 0; row < size; ++row)
				for (int col = 0; col < size; ++col)
				{
					double x = ((col + 0.5) * 2 / size - 1) * fTan * a.aspect;
					double y = ((row + 0.5) * 2 / size - 1) * fTan;
					if (a.circular && (x / a.aspect) * (x / a.aspect) + y * y > fTan * fTan)
						continue;
					size_t src = (size_t)CubeIndex(Vec3(x, y, -1), size) * 3;
					for (int k = 0; k < 3; ++k)
						img.rgb[((size_t)row * size + col) * 3 + k] = (float)vCube[src + k];
				}
			if (Mean(img) <= 0)
				return asError = "spot cone misses the transmitting region", false;
			aResult.faces.emplace_back(1, img);
		}
		else
		{
			CubeFaces(vCube, size, aResult);
		}
	}

	FinishProfile(aResult);
	return true;
}

} // namespace emission
