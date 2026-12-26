// Standalone smoke test for builders without Ogre or a window server.
#include "../src/RenderCore/TraceBackend.h"
#include <iostream>
#include <cmath>
#include <cassert>

int main(int argc,char **argv) {
    using namespace RenderCore;
    static_assert(sizeof(Camera)==128 && sizeof(Surface)==96 && sizeof(Pixel)==32);
    std::string reason;
    assert(!openBackend("cpu",reason) && reason.empty());
    assert(!openBackend("unknown",reason) && !reason.empty());
    auto device=openBackend(argc>1 ? argv[1] : "auto",reason);
    if (!device) {
        std::cout<<"CPU fallback: "<<reason<<'\n';
        return reason.empty() || (argc>2 && std::string(argv[2])=="required");
    }
    std::cout<<device->name()<<'\n';
    Scene scene;
    scene.vertices={{-2,-2,0,0},{2,-2,0,0},{0,2,0,0}};
    scene.triangles={{0,1,2,0}};
    scene.normalsUV.resize(6);
    scene.surfaces.resize(1);
    scene.surfaces[0].emissionRoughness={1,0,0,0};
    Camera cam{{0,0,1,.01f},{0,0,-1,10},{1,0,0,.1f},{0,1,0,0},{},{9,9,1,1},{1,0,0,0},{}};
    std::vector<Pixel> film;
    assert(device->trace(scene,cam,film,[]{return true;},reason)==Status::Cancelled);
    assert(film.empty());
    for (float z:{0.f,0.f,-1.f,0.f}) {
        for (auto &p:scene.vertices) p.z=z;
        auto status=device->trace(scene,cam,film,[]{return false;},reason);
        if (status!=Status::Success) { std::cerr<<reason<<'\n'; return 1; }
        assert(film.size()==81);
        auto center=film[40].colorDistance;
        assert(center.x==1 && center.y==0 && center.z==0 && std::abs(center.w-(1-z))<.001f);
    }

    // A green light behind the camera appears only through the mirror.
    scene.vertices.insert(scene.vertices.end(),{{-5,-5,2,0},{5,-5,2,0},{0,5,2,0}});
    scene.triangles.push_back({3,4,5,1});
    scene.normalsUV.resize(12);
    scene.surfaces.resize(2);
    scene.surfaces[0].baseReflection={0,0,0,1};
    scene.surfaces[0].emissionRoughness={};
    scene.surfaces[1].emissionRoughness={0,1,0,0};
    for (auto mode:{0u,3u}) {
        cam.modeLightsRowCube.x=mode;
        cam.sizeSamplesDepth.z=24;
        assert(device->trace(scene,cam,film,[]{return false;},reason)==Status::Success);
        auto c=film[40].colorDistance;
        assert(c.x==0 && c.y==1 && c.z==0);
    }
}
