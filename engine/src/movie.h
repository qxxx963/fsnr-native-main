#pragma once
// Theora (.ogv) movie playback for the OP/ED/logo movies. The soundtrack is the .fcd next to the
// video (root/data/opv/op01.ogv + op01.fcd), played as one-shot music; video follows a wall clock.
#include "gfx.h"
#include <string>

struct MovieImpl;
struct Movie {
    ~Movie();
    bool open(const std::string& vfsStem);   // e.g. "root/data/opv/op01" (no extension)
    bool update(float dt);                   // false once the last frame has been shown
    void draw();                             // letterboxed into the logical frame
    void close();
    bool active() const { return impl != nullptr; }
    static TexPtr frameAt(const std::string& vfsStem, float t);   // one decoded picture (gallery thumbnails), no audio
private:
    MovieImpl* impl = nullptr;
};
