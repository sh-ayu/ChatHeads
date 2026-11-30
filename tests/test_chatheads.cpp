// Standalone unit tests for ChatHeads core logic (no LeviLamina, no game).
#include "core/HeadFace.h"
#include "core/SkinGeometry.h"
#include "core/SenderMatcher.h"

#include <cstdio>
#include <vector>

using namespace chatheads;

static int gFailures = 0;
static int gChecks   = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        ++gChecks;                                                                                 \
        if (!(cond)) {                                                                             \
            ++gFailures;                                                                           \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                           \
        }                                                                                          \
    } while (0)

namespace {

std::vector<uint8_t> makeSkin(uint32_t w, uint32_t h) {
    std::vector<uint8_t> px(size_t(w) * h * 4, 0);
    return px;
}

void setPx(std::vector<uint8_t>& px, uint32_t w, uint32_t x, uint32_t y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    size_t i  = (size_t(y) * w + x) * 4;
    px[i]     = r;
    px[i + 1] = g;
    px[i + 2] = b;
    px[i + 3] = a;
}

void fillRect(std::vector<uint8_t>& px, uint32_t w, uint32_t x0, uint32_t y0, uint32_t n, uint8_t r, uint8_t g,
              uint8_t b, uint8_t a) {
    for (uint32_t y = y0; y < y0 + n; ++y)
        for (uint32_t x = x0; x < x0 + n; ++x) setPx(px, w, x, y, r, g, b, a);
}

void testFaceBasic() {
    auto skin = makeSkin(64, 64);
    fillRect(skin, 64, 8, 8, 8, 200, 100, 50, 0); // base alpha 0 -> must be forced opaque
    setPx(skin, 64, 40, 8, 0, 0, 255, 255);       // hat pixel at face (0,0)
    setPx(skin, 64, 41, 8, 0, 255, 0, 128);       // half-transparent hat at (1,0)

    FaceExtractOptions opts;
    opts.minOutSize = 8;
    auto face       = extractFace(skin, 64, 64, opts);
    CHECK(face.size == 8);
    CHECK(face.pixel(0, 0) == 0xFF0000FFu);  // hat wins
    CHECK(face.pixel(2, 2) == 0xFFC86432u);  // base, opaque
    uint32_t blended = face.pixel(1, 0);
    CHECK((blended >> 24) == 0xFF);
    CHECK(((blended >> 8) & 0xFF) > 100 && ((blended >> 8) & 0xFF) < 200); // green mixed in

    opts.hatLayer = false;
    auto noHat    = extractFace(skin, 64, 64, opts);
    CHECK(noHat.pixel(0, 0) == 0xFFC86432u);
}

void testFaceUpscaleAndHd() {
    auto skin = makeSkin(64, 64);
    fillRect(skin, 64, 8, 8, 8, 10, 20, 30, 255);
    auto face = extractFace(skin, 64, 64); // default minOutSize 32
    CHECK(face.size == 32);
    CHECK(face.pixel(31, 31) == 0xFF0A141Eu);

    auto hd = makeSkin(128, 128);
    fillRect(hd, 128, 16, 16, 16, 1, 2, 3, 255);
    setPx(hd, 128, 17, 16, 9, 9, 9, 255);
    FaceExtractOptions opts;
    opts.minOutSize = 1;
    auto hdFace     = extractFace(hd, 128, 128, opts);
    CHECK(hdFace.size == 16);
    CHECK(hdFace.pixel(1, 0) == 0xFF090909u);
    CHECK(hdFace.pixel(0, 0) == 0xFF010203u);
}

void testLegacyNotchTransparency() {
    auto skin = makeSkin(64, 32);
    fillRect(skin, 64, 8, 8, 8, 50, 50, 50, 255);
    fillRect(skin, 64, 40, 8, 8, 0, 0, 0, 255); // fully opaque black hat -> ignored
    FaceExtractOptions opts;
    opts.minOutSize = 8;
    auto face       = extractFace(skin, 64, 32, opts);
    CHECK(face.size == 8);
    CHECK(face.pixel(3, 3) == 0xFF323232u);

    setPx(skin, 64, 40, 8, 0, 0, 0, 0); // one transparent pixel -> hat used, alpha-tested
    auto face2 = extractFace(skin, 64, 32, opts);
    CHECK(face2.pixel(0, 0) == 0xFF323232u);
    CHECK(face2.pixel(1, 0) == 0xFF000000u);
}

void testFaceRejectsBadInput() {
    auto skin = makeSkin(64, 64);
    CHECK(extractFace(skin, 63, 64).empty());
    CHECK(extractFace(skin, 64, 48).empty());
    std::vector<uint8_t> tiny(16, 0);
    CHECK(extractFace(tiny, 64, 64).empty());
    CHECK(extractFace(skin, 64, 64).empty()); // Size-correct image without face data yet.
    fillRect(skin, 64, 8, 8, 8, 0, 0, 0, 255);
    auto face = extractFace(skin, 64, 64);
    CHECK(face.pixel(0, 0) == 0xFF000000u); // An opaque black face is valid.
}

void testRuns() {
    auto skin = makeSkin(64, 64);
    fillRect(skin, 64, 8, 8, 8, 1, 1, 1, 255);
    setPx(skin, 64, 12, 8, 255, 0, 0, 255);
    auto face = extractFace(skin, 64, 64);
    auto runs = buildRuns(face, 8);
    // Row 0: [0..3] black, [4] red, [5..7] black => 3 runs; 7 other rows => 1 run each.
    CHECK(runs.size() == 10);
    CHECK(runs[0].x0 == 0 && runs[0].len == 4 && runs[0].y == 0);
    CHECK(runs[1].x0 == 4 && runs[1].len == 1 && runs[1].argb == 0xFFFF0000u);
}

void testStripAndNormalize() {
    CHECK(stripFormatting("\xC2\xA7" "aSteve\xC2\xA7r") == "Steve");
    CHECK(normalizeName("  \xC2\xA7" "eAlex_99 ") == "alex_99");
    CHECK(normalizeName("") == "");
}

void testSenderWindow() {
    CHECK(senderWindow("<Steve> hello: world", 48) == "<Steve");
    CHECK(senderWindow("[Admin] Steve: hi", 48) == "[Admin] Steve");
    CHECK(senderWindow("Steve \xC2\xBB hi", 48) == "Steve ");
    CHECK(senderWindow("Steve joined the game", 8) == "Steve jo");
}

void testResolveSender() {
    std::vector<KnownPlayer> players = {
        {"steve", "2535400000000001"},
        {"alex", ""},
        {"steve pro", ""},
        {"al", ""},
    };

    // XUID wins over everything else.
    CHECK(resolveSender(1, "Alex", "2535400000000001", "<Alex> hi", players) == 0);
    // Exact username.
    CHECK(resolveSender(1, "\xC2\xA7" "bAlex", "", "<Alex> hi", players) == 1);
    // Prefixed username.
    CHECK(resolveSender(1, "[VIP] Alex", "", "", players) == 1);
    // Vanilla-like text.
    CHECK(resolveSender(1, "", "", "<Steve> hello alex", players) == 0);
    // Longest match at the same position ("steve pro" vs "steve").
    CHECK(resolveSender(1, "", "", "\xC2\xA7" "7[Mod] \xC2\xA7" "fSteve Pro: yo", players) == 2);
    // Earliest name wins; names inside the message body are ignored.
    CHECK(resolveSender(4, "", "", "Alex: where is steve?", players) == 1);
    // System messages.
    CHECK(resolveSender(4, "", "", "Alex joined the game", players) == 1);
    MatchOptions noSys;
    noSys.scanSystemMessages = false;
    CHECK(!resolveSender(4, "", "", "Alex joined the game", players, noSys).has_value());
    // Word boundaries: "alexander" must not match "alex"; short names are not scanned.
    CHECK(!resolveSender(1, "", "", "Alexander: hi", players).has_value());
    CHECK(!resolveSender(1, "", "", "al: hi", players).has_value());
    // ...but exact username still matches short names.
    CHECK(resolveSender(1, "Al", "", "", players) == 3);
    // Disabled text scan.
    MatchOptions noScan;
    noScan.scanText = false;
    CHECK(!resolveSender(1, "", "", "<Steve> hi", players, noScan).has_value());
    // Unknown.
    CHECK(!resolveSender(1, "Herobrine", "", "<Herobrine> hi", players).has_value());
    CHECK(!resolveSender(1, "Steve", "", "", {}).has_value());
}

// Head mesh of a real persona skin's "geometry.animated_face_persona-*" (32x64 frame, normalized UVs
// stored bottom-up). Front (z = -4) must map to the classic head-front square at (8,8)..(16,16).
std::vector<MeshPoly> buildMesh(std::vector<std::array<float, 3>> const& pos, std::vector<std::array<float, 2>> const& rawUv) {
    std::vector<MeshPoly> polys;
    for (size_t i = 0; i + 4 <= pos.size(); i += 4) {
        MeshPoly p;
        for (size_t k = i; k < i + 4; ++k) {
            p.pos.push_back(pos[k]);
            p.uv.push_back({rawUv[k][0], 1.0f - rawUv[k][1]});
        }
        polys.push_back(std::move(p));
    }
    return polys;
}

void testPersonaGeometry() {
    std::vector<std::array<float, 3>> pos;
    auto box = [&](float h, float lo, float hi) {
        pos = {
            {-h, hi, -h}, {h, hi, -h}, {h, hi, h},   {-h, hi, h},   {-h, lo, h},  {h, lo, h},
            {h, lo, -h},  {-h, lo, -h}, {-h, lo, h}, {-h, lo, -h},  {-h, hi, -h}, {-h, hi, h},
            {h, lo, -h},  {h, lo, h},  {h, hi, h},   {h, hi, -h},   {-h, lo, -h}, {h, lo, -h},
            {h, hi, -h},  {-h, hi, -h}, {h, lo, h},  {-h, lo, h},   {-h, hi, h},  {h, hi, h},
        };
    };
    std::vector<std::array<float, 2>> headUv = {
        {0.25f, 0.875f}, {0.5f, 0.875f}, {0.5f, 1.0f},   {0.25f, 1.0f},   {0.75f, 1.0f},  {0.5f, 1.0f},
        {0.5f, 0.875f},  {0.75f, 0.875f}, {0.0f, 0.75f}, {0.25f, 0.75f},  {0.25f, 0.875f}, {0.0f, 0.875f},
        {0.5f, 0.75f},   {0.75f, 0.75f}, {0.75f, 0.875f}, {0.5f, 0.875f}, {0.25f, 0.75f}, {0.5f, 0.75f},
        {0.5f, 0.875f},  {0.25f, 0.875f}, {0.75f, 0.75f}, {1.0f, 0.75f},  {1.0f, 0.875f}, {0.75f, 0.875f},
    };
    box(4.0f, 24.0f, 32.0f);
    auto head = frontFaceUv(buildMesh(pos, headUv));
    CHECK(head.has_value());
    auto headPx = uvToPixels(*head, 32, 64, 32, 64);
    CHECK(headPx && headPx->x == 8 && headPx->y == 8 && headPx->size == 8);

    std::vector<std::array<float, 2>> hatUv = headUv;
    for (auto& t : hatUv) t[1] -= 0.25f; // hat box sits one 16px row above in the stored (bottom-up) UVs
    box(4.5f, 23.5f, 32.5f);
    auto hat = frontFaceUv(buildMesh(pos, hatUv));
    CHECK(hat.has_value());
    auto hatPx = uvToPixels(*hat, 32, 64, 32, 64);
    CHECK(hatPx && hatPx->x == 8 && hatPx->y == 24 && hatPx->size == 8);

    // Animated textures stack frames: the first frame decides the scale, whichever axis they stack on.
    auto tall = uvToPixels(*head, 32, 64, 32, 192);
    CHECK(tall && tall->x == 8 && tall->y == 8 && tall->size == 8);
    auto wide = uvToPixels(*head, 32, 64, 96, 64);
    CHECK(wide && wide->x == 8 && wide->y == 8 && wide->size == 8);
    auto hd = uvToPixels(*head, 32, 64, 64, 128);
    CHECK(hd && hd->x == 16 && hd->y == 16 && hd->size == 16);
    CHECK(!uvToPixels(*head, 32, 64, 16, 64).has_value()); // smaller than one frame
    CHECK(!frontFaceUv({}).has_value());

    // Cropping at that rect, with the hat composited on top.
    auto tex = makeSkin(32, 64);
    fillRect(tex, 32, 8, 8, 8, 10, 20, 30, 255);
    setPx(tex, 32, 8, 24, 255, 0, 0, 255);
    FaceExtractOptions opts;
    opts.minOutSize = 8;
    auto face = extractFaceAt(tex, 32, 64, *headPx, &*hatPx, opts);
    CHECK(face.size == 8);
    CHECK(face.pixel(0, 0) == 0xFFFF0000u);
    CHECK(face.pixel(1, 1) == 0xFF0A141Eu);
    opts.hatLayer = false;
    CHECK(extractFaceAt(tex, 32, 64, *headPx, &*hatPx, opts).pixel(0, 0) == 0xFF0A141Eu);
    CHECK(extractFaceAt(tex, 32, 64, PixelRect{28, 8, 8}, nullptr, opts).empty()); // out of bounds
    CHECK(extractFaceAt(tex, 32, 64, PixelRect{8, 8, 6}, nullptr, opts).empty());  // not a multiple of 8
}

} // namespace

int main() {
    testFaceBasic();
    testFaceUpscaleAndHd();
    testLegacyNotchTransparency();
    testFaceRejectsBadInput();
    testRuns();
    testPersonaGeometry();
    testStripAndNormalize();
    testSenderWindow();
    testResolveSender();
    std::printf("%d/%d checks passed\n", gChecks - gFailures, gChecks);
    return gFailures == 0 ? 0 : 1;
}
