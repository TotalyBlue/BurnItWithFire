#pragma once

#include "SpiderMesh.h"

// Loads and measures replacer meshes in the background, once per skeleton + mesh pair.
namespace SpiderBody
{
	struct Info
	{
		std::atomic<bool> ready{ false };
		SpiderMesh::Trunk trunk;  // valid once ready; trunk.measured is false if the files could not be used
		std::string       mesh;
	};
	std::shared_ptr<Info> Request(RE::Actor* a_actor);
}
