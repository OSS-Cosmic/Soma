#include "graphics/Lipsync.h"
#include "graphics/RotationAccumulator.h"
#include "system/Trace.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

using namespace hpl;

// Quaternion.cpp pulls in the whole math library; this is all that is used of it.
cQuaternion::cQuaternion(float afW, float afX, float afY, float afZ) : v(afX, afY, afZ), w(afW) {}

static bool Close(float a, float b, float e = 1e-4f) { return std::fabs(a - b) < e; }

// ---- .anno writer: the inverse of the loader ----
struct cPhoneme { const char *msName; float mfWeight; };
static void PutU32(std::vector<uint8_t>& v, uint32_t x) { for(int i=0;i<4;++i) v.push_back((uint8_t)(x>>(8*i))); }
static uint32_t GetU32(const uint8_t *p) { return p[0] | p[1]<<8 | p[2]<<16 | (uint32_t)p[3]<<24; }
static void PutArticulation(std::vector<uint8_t>& v, int s, int e, std::vector<cPhoneme> p)
{
	PutU32(v, s); PutU32(v, e); PutU32(v, (uint32_t)p.size());
	for(auto& c : p)
	{
		char name[3] = {};
		std::memcpy(name, c.msName, std::min<size_t>(3, std::strlen(c.msName)));
		v.insert(v.end(), name, name+3);
		uint32_t b; std::memcpy(&b, &c.mfWeight, 4); PutU32(v, b);
	}
}
static std::vector<uint8_t> Encrypt(std::vector<uint8_t> v, uint8_t pad = 0)
{
	const uint32_t k[4] = {0x8F812A90, 0x71823FAD, 0x0317FAB7, 0xC3856AA5};
	while(v.size() % 8) v.push_back(pad);
	for(size_t off=0; off < v.size()/2; off+=8)
	{
		uint32_t a = GetU32(&v[off]), b = GetU32(&v[off+4]), sum = 0;
		for(int i=0;i<32;++i)
		{
			sum += 0x9E3779B9;
			a += ((b<<4)+k[0]) ^ (b+sum) ^ ((b>>5)+k[1]);
			b += ((a<<4)+k[2]) ^ (a+sum) ^ ((a>>5)+k[3]);
		}
		std::vector<uint8_t> o; PutU32(o, a); PutU32(o, b);
		std::memcpy(&v[off], o.data(), 8);
	}
	return v;
}
static std::vector<uint8_t> Header(uint32_t n, uint32_t magic = 0x414E4E4F, uint32_t version = 0)
{
	std::vector<uint8_t> v; PutU32(v, magic); PutU32(v, version); PutU32(v, n); return v;
}

static void TestLoad()
{
	auto v = Header(3);
	PutArticulation(v, 0, 100, {{"x", 1.0f}});
	PutArticulation(v, 100, 200, {{"AA", 0.8f}, {"m", 0.2f}});
	PutArticulation(v, 200, 300, {{"m", 1.0f}});
	cLipsync l; std::string err;
	HPL_Assert(l.Load(Encrypt(v), &err));
	HPL_Assert(Close(l.GetTotalLength(), 0.3f));

	const int kM = cLipsync::GetViseme(cLipsync::GetPhoneme("m"), 17);
	float w[17];
	l.GetVisemeWeights(0.0f, 17, w);
	HPL_Assert(Close(w[16], 1) && Close(w[0], 0));
	l.GetVisemeWeights(0.05f, 17, w); // half way from silence to AA + m
	HPL_Assert(Close(w[16], .5f) && Close(w[0], .4f) && Close(w[kM], .1f));
	l.GetVisemeWeights(0.15f, 17, w); // AA goes away, m in both
	HPL_Assert(Close(w[0], .4f) && Close(w[kM], .6f) && Close(w[16], 0));
	l.GetVisemeWeights(5.0f, 17, w); // past the end: the last one
	HPL_Assert(Close(w[kM], 1));
	l.GetVisemeWeights(-1.0f, 17, w);
	HPL_Assert(Close(w[16], 1));
}

static void TestBadFiles()
{
	cLipsync l; std::string err;
	HPL_Assert(!l.Load({}, &err));
	HPL_Assert(!l.Load(Encrypt(Header(0, 0x12345678)), &err));
	HPL_Assert(!l.Load(Encrypt(Header(0, 0x414E4E4F, 1)), &err));
	HPL_Assert(!l.Load(Encrypt(Header(0xFFFFFFFF)), &err));

	auto v = Header(1); PutU32(v, 0); PutU32(v, 10); PutU32(v, 0x7FFFFFFF);
	HPL_Assert(!l.Load(Encrypt(v), &err));

	// Any truncation must fail cleanly, with nothing left behind.
	v = Header(4);
	for(int i=0;i<4;++i) PutArticulation(v, i*10, i*10+10, {{"AA", .5f}, {"b", .5f}});
	for(size_t n=0; n<=v.size()-8; ++n) // Less than a block could be padding
	{
		std::vector<uint8_t> cut(v.begin(), v.begin()+n);
		// Zero padding could pass for an articulation without phonemes.
		HPL_Assert(!l.Load(Encrypt(cut, 0xFF), &err) && l.IsEmpty());
	}
	HPL_Assert(l.Load(Encrypt(v), &err));
}

static void TestMapping()
{
	HPL_Assert(cLipsync::GetPhoneme("AA") == 0 && cLipsync::GetPhoneme("ZH") == 38);
	HPL_Assert(cLipsync::GetPhoneme("x") == -1 && cLipsync::GetPhoneme("") == -1);
	for(int num : {17, 12, 9})
	{
		HPL_Assert(cLipsync::GetViseme(-1, num) == num-1);
		for(int p=0;p<39;++p)
		{
			int i = cLipsync::GetViseme(p, num);
			HPL_Assert(i >= 0 && i < (num == 9 ? 9 : num-1)); // the set of 9 shares closed lips (m, b, p) with silence
		}
		// Lips closed / teeth on lip look the same within each group.
		auto V = [&](const char *n){ return cLipsync::GetViseme(cLipsync::GetPhoneme(n), num); };
		HPL_Assert(V("m") == V("b") && V("m") == V("p") && V("f") == V("v") && V("m") != V("AA"));
	}
}

static cQuaternion RotY(float deg) { float h = deg*3.14159265f/360; return cQuaternion(std::cos(h), 0, std::sin(h), 0); }
static float AngleTo(const cQuaternion& a, const cQuaternion& b)
{
	float d = std::fabs(a.w*b.w + a.v.x*b.v.x + a.v.y*b.v.y + a.v.z*b.v.z);
	return 2*std::acos(std::min(1.0f, d))*180/3.14159265f;
}
static void TestRotationBlend()
{
	cRotationAccumulator acc;
	HPL_Assert(acc.IsEmpty());

	// The same rotation with opposite signs must not cancel out or flip.
	cQuaternion q = RotY(100), n(-q.w, -q.v.x, -q.v.y, -q.v.z);
	acc.Add(q, .5f); acc.Add(n, .5f);
	HPL_Assert(AngleTo(acc.Resolve(), q) < .1f);
	HPL_Assert(acc.IsEmpty());

	// Half way between two large rotations: through 175, not through 0.
	acc.Add(RotY(120), .5f); acc.Add(RotY(230), .5f);
	HPL_Assert(AngleTo(acc.Resolve(), RotY(175)) < .1f);

	// A lone partial weight stays partial (visemes), whatever the sign.
	acc.Add(RotY(20), .5f);
	HPL_Assert(AngleTo(acc.Resolve(), RotY(10)) < .1f);
	cQuaternion s = RotY(20);
	acc.Add(cQuaternion(-s.w, -s.v.x, -s.v.y, -s.v.z), .5f);
	HPL_Assert(AngleTo(acc.Resolve(), RotY(10)) < .1f);
}

int main(int argc, char **argv)
{
	TestLoad();
	TestBadFiles();
	TestMapping();
	TestRotationBlend();

	// Optional: check real files, given as arguments.
	int bad = 0;
	for(int i=1;i<argc;++i)
	{
		std::ifstream f(argv[i], std::ios::binary);
		std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
		cLipsync l; std::string err;
		if(!l.Load(d, &err)) { std::printf("%s: %s\n", argv[i], err.c_str()); ++bad; }
	}
	if(argc > 1) std::printf("%d files, %d bad\n", argc-1, bad);
	return bad ? 1 : 0;
}
