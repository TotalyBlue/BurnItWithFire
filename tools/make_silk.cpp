// Makes the silk strand: dist/meshes/BurnItWithFire/silk.nif and dist/textures/BurnItWithFire/silk.dds.
// Needs nifly (https://github.com/ousnius/nifly): g++ -std=c++17 -Inifly/include -Inifly/external make_silk.cpp libnifly.a
#include "NifFile.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
using namespace nifly;

int main(int argc, char** argv)
{
	const std::string dist = argc > 1 ? argv[1] : "dist";
	NifFile           nif;
	nif.Create(NiVersion::getSSE());
	auto& hdr = nif.GetHeader();
	{
		auto root = std::make_unique<BSFadeNode>();
		root->name.get() = "BurnItWithFireSilk";
		root->flags = 524302;
		hdr.ReplaceBlock(0, std::move(root));
	}
	// Two crossed strips from the origin (the spider) up along +Z.
	constexpr float       kLen = 1024.0f, kHalf = 1.6f;
	std::vector<Vector3>  v, n;
	std::vector<Vector2>  uv;
	std::vector<Triangle> t;
	for (int k = 0; k < 2; ++k) {
		const Vector3 side = k ? Vector3(0, kHalf, 0) : Vector3(kHalf, 0, 0), nrm = k ? Vector3(1, 0, 0) : Vector3(0, 1, 0);
		const auto    at = static_cast<uint16_t>(v.size());
		for (int i = 0; i <= 8; ++i) {
			const Vector3 mid(0, 0, kLen * i / 8.0f);
			v.push_back(mid - side);
			v.push_back(mid + side);
			uv.push_back({ 0.0f, i / 8.0f });
			uv.push_back({ 1.0f, i / 8.0f });
			n.push_back(nrm);
			n.push_back(nrm);
			if (i < 8) {
				const auto a = static_cast<uint16_t>(at + 2 * i);
				t.push_back(Triangle(a, a + 1, a + 2));
				t.push_back(Triangle(a + 1, a + 3, a + 2));
			}
		}
	}
	auto* shape = nif.CreateShapeFromData("Silk", &v, &t, &uv, &n);
	auto  sh = std::make_unique<BSEffectShaderProperty>();
	shape->flags = 524302;
	shape->SetVertexColors(true);
	sh->shaderFlags1 = 0x80000008;  // depth test, vertex alpha (as on the game's webs)
	sh->shaderFlags2 = 0x40000030;  // both sides, vertex colours, lit by the room
	sh->sourceTexture.get() = "textures\\BurnItWithFire\\silk.dds";
	sh->textureClampMode = 3 | (255u << 8);
	sh->falloffStartOpacity = sh->falloffStopOpacity = 1.0f;
	sh->baseColor = Color4(1.0f, 1.0f, 1.0f, 0.9f);
	sh->baseColorScale = 1.0f;
	hdr.DeleteBlock(*shape->ShaderPropertyRef());
	shape->ShaderPropertyRef()->index = hdr.AddBlock(std::move(sh));
	auto al = std::make_unique<NiAlphaProperty>();
	al->flags = 4333;  // blend, no test
	al->threshold = 0;
	nif.AssignAlphaProperty(shape, std::move(al));
	if (nif.Save(dist + "/meshes/BurnItWithFire/silk.nif")) {
		return 1;
	}

	// 16x4, uncompressed, with mipmaps: opaque in the middle, clear at the edges.
	std::ofstream f(dist + "/textures/BurnItWithFire/silk.dds", std::ios::binary);
	uint32_t      h[32]{};
	h[0] = 0x20534444; h[1] = 124; h[2] = 0x2100F; h[3] = 4; h[4] = 16; h[5] = 64; h[7] = 5;
	h[19] = 32; h[20] = 0x41; h[22] = 32; h[23] = 0xFF0000; h[24] = 0xFF00; h[25] = 0xFF; h[26] = 0xFF000000; h[27] = 0x401008;
	f.write(reinterpret_cast<char*>(h), 128);
	for (int w = 16, hh = 4, m = 0; m < 5; ++m, w = std::max(1, w / 2), hh = std::max(1, hh / 2)) {
		for (int y = 0; y < hh; ++y) {
			for (int x = 0; x < w; ++x) {
				float a = 0;
				for (int s = 0; s < 8; ++s) {
					const float u = std::fabs((x + (s + 0.5f) / 8.0f) / w - 0.5f) * 2.0f;
					a += std::max(0.0f, 1.0f - u * u) / 8.0f;
				}
				const unsigned char px[4] = { 235, 232, 228, static_cast<unsigned char>(255.0f * a) };
				f.write(reinterpret_cast<const char*>(px), 4);
			}
		}
	}
	return f ? 0 : 1;
}
