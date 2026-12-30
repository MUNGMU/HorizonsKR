// The shared Animal Crossing look (theme.h): style, fonts and icons.
#include "ui/theme.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#if defined(NX_HAVE_ZLIB)
#include <zlib.h>
#endif

// stb_truetype, the rasterizer Dear ImGui already uses. A second static copy so a system font can be rejected
// before it is merged: a face ImGui cannot parse fails the whole atlas.
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"

#if __has_include(<nx/runtime.h>) && !defined(NX_LAUNCHER_UI)
#include <nx/runtime.h>
#define THEME_LOG(...) nx::log(__VA_ARGS__)
#else  // the launcher: no runtime, stderr
#include <cstdio>
#define THEME_LOG(fmt, ...) std::fprintf(stderr, fmt "\n", __VA_ARGS__)
#endif

#include "ui/i18n.h"
#include "imgui_internal.h"  // the last item's flags and focus (theme_button, theme_nav_focused)
#include "ui/IconsLucide.h"  // IconFontCppHeaders: the codepoints of assets/fonts/Lucide-launcher.ttf

namespace nx::ui {

// Subset of Noto Sans (SIL OFL 1.1): the menu's CJK glyphs when the system face is missing or unreadable.
extern const unsigned char kUiCjkTtf[];
extern const int kUiCjkTtfSize;
extern const unsigned char kUiHangulTtf[];
extern const int kUiHangulTtfSize;

namespace {

#if defined(NX_HAVE_ZLIB)
#include "ui_icon_pngs.inc"  // the build's (nx_ui_icons, CMakeLists.txt): assets/ui_icons/<name>.png as bytes

// The picture of each ThemeIcon drawn solid: assets/ui_icons/<name>.png, the icon's coverage in its alpha.
#define UI_ICON(e, name) {e, #name, kUiIconPng_##name, sizeof kUiIconPng_##name}
const struct {
    int icon;
    const char* name;
    const unsigned char* png;
    size_t size;
} kUiIcons[] = {
    UI_ICON(kIconLeaf, leaf),         UI_ICON(kIconScreen, screen),       UI_ICON(kIconNote, note),
    UI_ICON(kIconController, controller), UI_ICON(kIconSignal, signal),   UI_ICON(kIconHammer, hammer),
    UI_ICON(kIconInfo, info),         UI_ICON(kIconHouse, house),         UI_ICON(kIconGear, gear),
    UI_ICON(kIconFolder, folder),     UI_ICON(kIconBox, box),             UI_ICON(kIconPlay, play),
    UI_ICON(kIconArrow, arrow),       UI_ICON(kIconKey, key),             UI_ICON(kIconCheck, check),
    UI_ICON(kIconCross, cross),       UI_ICON(kIconPlus, plus),           UI_ICON(kIconWarning, warning),
    UI_ICON(kIconText, text),         UI_ICON(kIconTrash, trash),         UI_ICON(kIconGlobe, globe),
    UI_ICON(kIconMonitorDown, monitor_down), UI_ICON(kIconRefresh, refresh), UI_ICON(kIconHeart, heart),
    UI_ICON(kIconPuzzle, puzzle),     UI_ICON(kIconDownload, download),
};
#undef UI_ICON

// A PNG's alpha, as the icons are saved: 8-bit grey and alpha or RGBA, not interlaced. Empty for anything else.
std::vector<unsigned char> png_alpha(const unsigned char* d, size_t n, int& w, int& h) {
    static const unsigned char kSig[8] = {137, 'P', 'N', 'G', 13, 10, 26, 10};
    if (n < 8 || std::memcmp(d, kSig, 8) != 0) return {};
    auto be32 = [](const unsigned char* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | p[2] << 8 | p[3]; };
    std::vector<unsigned char> z;  // the IDAT chunks' zlib stream
    int ch = 0;
    w = h = 0;
    for (size_t o = 8; o + 12 <= n;) {
        const size_t len = be32(d + o);
        const unsigned char *type = d + o + 4, *data = d + o + 8;
        if (len > n - o - 12) return {};
        if (!std::memcmp(type, "IHDR", 4) && len >= 13) {
            w = int(be32(data)), h = int(be32(data + 4));
            ch = data[8] != 8 || data[12] != 0 ? 0 : data[9] == 6 ? 4 : data[9] == 4 ? 2 : 0;
        } else if (!std::memcmp(type, "IDAT", 4)) {
            z.insert(z.end(), data, data + len);
        } else if (!std::memcmp(type, "IEND", 4)) {
            break;
        }
        o += 12 + len;
    }
    if (!ch || w <= 0 || h <= 0 || w > 4096 || h > 4096) return {};
    const size_t stride = size_t(w) * ch;
    std::vector<unsigned char> raw((stride + 1) * size_t(h));
    uLongf got = uLongf(raw.size());
    if (uncompress(raw.data(), &got, z.data(), uLong(z.size())) != Z_OK || got != raw.size()) return {};
    std::vector<unsigned char> alpha(size_t(w) * size_t(h));
    for (int y = 0; y < h; y++) {  // each row's filter undone (PNG, 7.3 and 9)
        unsigned char* r = raw.data() + size_t(y) * (stride + 1) + 1;
        const unsigned char* up = y ? r - (stride + 1) : nullptr;
        const int filter = r[-1];
        for (size_t x = 0; x < stride; x++) {
            const int a = x >= size_t(ch) ? r[x - ch] : 0, b = up ? up[x] : 0, c = up && x >= size_t(ch) ? up[x - ch] : 0;
            int p = 0;
            if (filter == 1) p = a;
            else if (filter == 2) p = b;
            else if (filter == 3) p = (a + b) / 2;
            else if (filter == 4) {
                const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
                p = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
            } else if (filter != 0) {
                return {};
            }
            r[x] = (unsigned char)(r[x] + p);
        }
        for (int x = 0; x < w; x++) alpha[size_t(y) * w + x] = r[size_t(x) * ch + ch - 1];
    }
    return alpha;
}
#endif

// The solid icons' pictures, decoded once. None without zlib: theme_icon draws line icons instead.
struct IconPicture {
    int icon, side;
    std::vector<unsigned char> alpha;
};
const std::vector<IconPicture>& icon_pictures() {
    static const std::vector<IconPicture> pictures = [] {
        std::vector<IconPicture> v;
#if defined(NX_HAVE_ZLIB)
        for (const auto& ui : kUiIcons) {
            int w = 0, h = 0;
            std::vector<unsigned char> a = png_alpha(ui.png, ui.size, w, h);
            if (a.empty() || w != h) THEME_LOG("ui: assets/ui_icons/%s.png is not a square 8-bit PNG with alpha", ui.name);
            else v.push_back({ui.icon, w, std::move(a)});
        }
#endif
        return v;
    }();
    return pictures;
}

// The solid icons in the font atlas, each at the sizes the menus draw (times the scale the fonts are built at): both
// renderers draw them with the atlas, no texture of their own.
struct BakedIcon {
    int icon, rect, px;
};
std::vector<BakedIcon> g_baked_icons;

// The emblem (theme_emblem): assets/icons/roundedIcon.png as RGBA, baked into the atlas like the icons, in colour.
constexpr int kEmblemIcon = -1, kEmblemSide = 256;
const unsigned char kEmblemRgba[] = {
#include "ui/emblem.inc"
};
static_assert(sizeof kEmblemRgba == size_t(kEmblemSide) * kEmblemSide * 4, "emblem.inc: tools/make_emblem.py");

// Each source pixel under baked pixel (x, y) of a picture n pixels square shrunk by k, with the share it covers.
template <class F> void for_area(int n, float k, int x, int y, F&& f) {
    const float x0 = x * k, x1 = x0 + k, y0 = y * k, y1 = y0 + k;
    for (int sy = int(y0); sy < std::min(n, int(std::ceil(y1))); sy++) {
        const float wy = std::min(y1, sy + 1.0f) - std::max(y0, float(sy));
        for (int sx = int(x0); sx < std::min(n, int(std::ceil(x1))); sx++)
            f(size_t(sy) * n + sx, wy * (std::min(x1, sx + 1.0f) - std::max(x0, float(sx))));
    }
}

void add_icon_rects(float scale) {
    g_baked_icons.clear();
    // The tabs' 64 and 43 px; 16, 24 and 32 for icons in marks and buttons (theme_icon); the arrow also at the
    // capitals' height of F1's 26 px text (Nunito's caps are 0.517 of its line) over the 222 of its 256 px it fills.
    for (const IconPicture& pic : icon_pictures())
        for (float size : {64.0f, 42.67f, 32.0f, 24.0f, 16.0f, pic.icon == kIconArrow ? 15.5f : 0.0f}) {
            if (size == 0) continue;
            const int px = std::max(1, int(std::round(size * scale)));
            g_baked_icons.push_back({pic.icon, ImGui::GetIO().Fonts->AddCustomRectRegular(px, px), px});
        }
    // The emblem's tile: the settings header's 56 px (14/16 of 64), the launcher's 72 and 88 (twice its 36 or 44 px r).
    for (float size : {56.0f, 72.0f, 88.0f}) {
        const int px = std::max(1, int(std::round(size * scale)));
        g_baked_icons.push_back({kEmblemIcon, ImGui::GetIO().Fonts->AddCustomRectRegular(px, px), px});
    }
}

// Each icon's coverage written into its rects of the built atlas, scaled down by area, so an edge pixel gets the
// share of the picture it covers.
void fill_icon_rects() {
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    unsigned char* tex = nullptr;
    int tw = 0, th = 0;
    atlas->GetTexDataAsRGBA32(&tex, &tw, &th);
    if (!tex) return;
    for (const IconPicture& pic : icon_pictures()) {
        const int n = pic.side;
        for (const BakedIcon& b : g_baked_icons) {
            const ImFontAtlasCustomRect* r = b.icon == pic.icon ? atlas->GetCustomRectByIndex(b.rect) : nullptr;
            if (!r || !r->IsPacked()) continue;
            const float k = float(n) / float(b.px);  // source pixels per baked pixel
            for (int y = 0; y < b.px; y++)
                for (int x = 0; x < b.px; x++) {
                    float sum = 0;
                    for_area(n, k, x, y, [&](size_t i, float w) { sum += pic.alpha[i] * w; });
                    unsigned char* d = tex + (size_t(r->Y + y) * tw + r->X + x) * 4;
                    d[0] = d[1] = d[2] = 255;
                    d[3] = (unsigned char)std::clamp(std::round(sum / (k * k)), 0.0f, 255.0f);
                }
        }
    }
    // The emblem in colour: each channel weighted by its alpha, so the transparent corners' black does not bleed in.
    for (const BakedIcon& b : g_baked_icons) {
        const ImFontAtlasCustomRect* r = b.icon == kEmblemIcon ? atlas->GetCustomRectByIndex(b.rect) : nullptr;
        if (!r || !r->IsPacked()) continue;
        const float k = float(kEmblemSide) / float(b.px);
        for (int y = 0; y < b.px; y++)
            for (int x = 0; x < b.px; x++) {
                float s[4] = {};
                for_area(kEmblemSide, k, x, y, [&](size_t i, float w) {
                    const unsigned char* p = kEmblemRgba + i * 4;
                    const float a = p[3] * w;
                    s[0] += p[0] * a, s[1] += p[1] * a, s[2] += p[2] * a, s[3] += a;
                });
                unsigned char* d = tex + (size_t(r->Y + y) * tw + r->X + x) * 4;
                for (int ch = 0; ch < 3; ch++) d[ch] = (unsigned char)(s[3] > 0 ? std::round(s[ch] / s[3]) : 0);
                d[3] = (unsigned char)std::clamp(std::round(s[3] / (k * k)), 0.0f, 255.0f);
            }
    }
}

// A solid icon from the atlas in a `size` square centred at c, turned `turns` quarter turns (hz_icon). False: none.
bool draw_baked(ImDrawList* dl, int icon, ImVec2 c, float size, ImU32 col, int turns) {
    // The baked size nearest the one drawn, in the atlas's pixels (the launcher builds its fonts at the display's density).
    const float want = size / ImGui::GetIO().FontGlobalScale;
    const BakedIcon* best = nullptr;
    for (const BakedIcon& b : g_baked_icons)
        if (b.icon == icon && (!best || std::fabs(float(b.px) - want) < std::fabs(float(best->px) - want))) best = &b;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    const ImFontAtlasCustomRect* r = best ? atlas->GetCustomRectByIndex(best->rect) : nullptr;
    if (!r || !r->IsPacked()) return false;
    ImVec2 uv0, uv1;
    atlas->CalcCustomRectUV(r, &uv0, &uv1);
    // Drawn pixel for pixel when the baked size is the one asked for (within a pixel): its corner on a whole pixel, so
    // the filter does not blur it again. Else stretched to the size asked for.
    const float unit = ImGui::GetIO().FontGlobalScale;  // a display pixel, in ImGui's units
    ImVec2 a(c.x - size * 0.5f, c.y - size * 0.5f), z(c.x + size * 0.5f, c.y + size * 0.5f);
    if (std::fabs(float(best->px) - want) <= 1.0f) {
        a = ImVec2(std::round(a.x / unit) * unit, std::round(a.y / unit) * unit);
        z = ImVec2(a.x + best->px * unit, a.y + best->px * unit);
    }
    // The picture's corners clockwise from the top left; each screen corner shows the one `turns` before it.
    const ImVec2 uv[4] = {uv0, ImVec2(uv1.x, uv0.y), uv1, ImVec2(uv0.x, uv1.y)};
    auto at = [&](int k) { return uv[(k - turns % 4 + 4) % 4]; };
    dl->AddImageQuad(atlas->TexID, a, ImVec2(z.x, a.y), z, ImVec2(a.x, z.y), at(0), at(1), at(2), at(3), col);
    return true;
}

// A rounded sans font from the system for the menus, plus a CJK one when the menu language needs it. Searched in
// the usual places of each OS; ImGui's built-in font when none is found.
std::string find_font(bool cjk, const std::string& user_font) {
    namespace fs = std::filesystem;
    std::vector<std::string> c;
    if (cjk) {
        c = {"/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc",
             "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Bold.ttc",
             "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/System/Library/Fonts/PingFang.ttc",
             "/System/Library/Fonts/Hiragino Sans GB.ttc", "C:\\Windows\\Fonts\\msyhbd.ttc",
             "C:\\Windows\\Fonts\\YuGothB.ttc", "C:\\Windows\\Fonts\\malgunbd.ttf",
             "/system/fonts/NotoSansCJK-Regular.ttc"};
    } else {
        if (!user_font.empty()) c.push_back(user_font);  // a font of the player's choice
        for (const char* p :
             {"/usr/share/fonts/truetype/nunito/Nunito-Bold.ttf", "/usr/share/fonts/truetype/quicksand/Quicksand-Bold.ttf",
              "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf", "/usr/share/fonts/noto/NotoSans-Bold.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
              "/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf", "/System/Library/Fonts/Supplemental/Arial Rounded Bold.ttf",
              "/System/Library/Fonts/Helvetica.ttc", "C:\\Windows\\Fonts\\segoeuib.ttf", "C:\\Windows\\Fonts\\arialbd.ttf",
              "/system/fonts/RobotoStatic-Regular.ttf", "/system/fonts/Roboto-Regular.ttf"})
            c.push_back(p);
    }
    std::error_code ec;
    for (const auto& p : c)
        if (fs::is_regular_file(fs::u8path(p), ec)) return p;
    return "";
}

// True when stb can draw `cp` from face 0. CFF2 variable fonts (some Android Noto Sans builds) fail this and must
// not be merged: one unreadable face fails the whole atlas, and the menu then falls back to "?".
bool file_draws(const std::string& path, int cp) {
    namespace fs = std::filesystem;
    std::ifstream in(fs::u8path(path), std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    const std::streamoff n = in.tellg();
    if (n <= 0 || n > 40 * 1024 * 1024) return false;
    in.seekg(0);
    std::vector<unsigned char> data(static_cast<size_t>(n));
    if (!in.read(reinterpret_cast<char*>(data.data()), n)) return false;
    const int off = stbtt_GetFontOffsetForIndex(data.data(), 0);
    if (off < 0) return false;
    stbtt_fontinfo info;
    return stbtt_InitFont(&info, data.data(), off) && stbtt_FindGlyphIndex(&info, cp) != 0;
}

// A font with Cyrillic and the rest of the extended ranges, merged under the menu font: rounded fonts such as
// Quicksand have no Cyrillic. Glyphs the menu font has keep its look.
std::string find_cover_font(const std::string& latin) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (const char* p :
         {"/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf", "/usr/share/fonts/noto/NotoSans-Bold.ttf",
          "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
          "/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf", "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
          "C:\\Windows\\Fonts\\segoeuib.ttf", "C:\\Windows\\Fonts\\arialbd.ttf",
          "/system/fonts/NotoSans-Regular.ttf", "/system/fonts/NotoSans-VF.ttf",
          "/system/fonts/RobotoStatic-Regular.ttf", "/system/fonts/Roboto-Regular.ttf"})
        if (latin != p && fs::is_regular_file(fs::u8path(p), ec) && file_draws(p, 0x0416)) return p;  // Ж
    return "";
}

// Dear ImGui 1.91 draws with stb_truetype, which reads TrueType and CFF but not CFF2. Android 15+ ships
// /system/fonts/NotoSansCJK-Regular.ttc as a CFF2 variable collection, and merging it fails the whole atlas.
int preferred_cjk_face(const std::string& lang) {
    if (lang == "zh-CN") return 2;  // Noto CJK collection: JP, KR, SC, TC, HK
    if (lang == "zh-TW") return 3;
    if (lang == "ko") return 1;
    return 0;
}

int cjk_face_index(const unsigned char* data, int faces, int prefer) {
    auto draws_han = [&](int i) {
        if (i < 0 || i >= faces) return false;
        const int off = stbtt_GetFontOffsetForIndex(data, i);
        if (off < 0) return false;
        stbtt_fontinfo info;
        if (!stbtt_InitFont(&info, data, off)) return false;
        return stbtt_FindGlyphIndex(&info, 0x4E2D) != 0;  // 中
    };
    if (draws_han(prefer)) return prefer;
    for (int i = 0; i < faces; i++)
        if (draws_han(i)) return i;
    return -1;
}

bool usable_cjk_file(const std::string& path, int prefer, int* index) {
    namespace fs = std::filesystem;
    std::ifstream in(fs::u8path(path), std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    const std::streamoff n = in.tellg();
    if (n <= 0 || n > 80 * 1024 * 1024) return false;
    in.seekg(0);
    std::vector<unsigned char> data(static_cast<size_t>(n));
    if (!in.read(reinterpret_cast<char*>(data.data()), n)) return false;
    int faces = stbtt_GetNumberOfFonts(data.data());
    if (faces <= 0) faces = 1;
    const int face = cjk_face_index(data.data(), faces, prefer);
    if (face < 0) return false;
    *index = face;
    return true;
}

#if defined(__ANDROID__)
bool name_looks_cjk(std::string name) {
    for (char& ch : name) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    for (const char* k : {"cjk", "fallback", "misans", "harmony", "sourcehan", "notosanssc", "notosanstc", "notoserif",
                          "droidsans", "hans", "hant", "chinese"})
        if (name.find(k) != std::string::npos) return true;
    return false;
}
#endif

// The first face stb can draw 中 from. `index` is its number inside a collection.
std::string find_cjk_font(const std::string& lang, const std::string& user_font, int* index) {
    namespace fs = std::filesystem;
    const int prefer = preferred_cjk_face(lang);
    std::vector<std::string> c;
    if (!user_font.empty()) c.push_back(user_font);
    for (const char* p : {"/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc",
                          "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc",
                          "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Bold.ttc",
                          "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                          "/System/Library/Fonts/PingFang.ttc", "/System/Library/Fonts/Hiragino Sans GB.ttc",
                          "C:\\Windows\\Fonts\\msyhbd.ttc", "C:\\Windows\\Fonts\\YuGothB.ttc",
                          "C:\\Windows\\Fonts\\malgunbd.ttf", "/system/fonts/NotoSansCJK-Regular.ttc",
                          "/system/fonts/NotoSansCJK-Regular.otf", "/product/fonts/NotoSansCJK-Regular.ttc",
                          "/system/fonts/NotoSansSC-Regular.otf", "/system/fonts/NotoSansHans-Regular.otf",
                          "/system/fonts/DroidSansFallbackFull.ttf", "/system/fonts/DroidSansFallback.ttf",
                          "/system/fonts/NotoSerifCJK-Regular.ttc", "/product/fonts/NotoSerifCJK-Regular.ttc"})
        c.push_back(p);
    std::error_code ec;
#if defined(__ANDROID__)
    for (const char* dir : {"/system/fonts", "/product/fonts", "/system_ext/fonts"}) {
        fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
        for (int n = 0; !ec && it != end && n < 400; it.increment(ec), n++) {
            if (!it->is_regular_file(ec)) continue;
            const std::string name = it->path().filename().string();
            if (!name_looks_cjk(name)) continue;
            c.push_back(it->path().string());
        }
        ec.clear();
    }
#endif
    for (const std::string& p : c) {
        if (!fs::is_regular_file(fs::u8path(p), ec)) continue;
        if (usable_cjk_file(p, prefer, index)) return p;
    }
    return "";
}

struct Embedded {
    const void* data = nullptr;
    int size = 0;
};
Embedded g_embedded_body, g_embedded_title, g_embedded_icons;
ImFont* g_icon_font = nullptr;  // the last theme_build_fonts' ThemeFonts::icons (theme_icon)

}  // namespace

void theme_set_embedded_fonts(const void* body, int body_size, const void* title, int title_size) {
    g_embedded_body = {body, body_size};
    g_embedded_title = {title, title_size};
}

void theme_set_embedded_icons(const void* data, int size) { g_embedded_icons = {data, size}; }

float theme_scale(float width, float height) {
    if (height > width) return std::clamp(width / 720.0f, 0.6f, 4.0f);
    return std::clamp(std::min(width / 1280.0f, height / 720.0f), 0.6f, 4.0f);
}

namespace {
constexpr int kUserScales[] = {50, 60, 70, 80, 90, 100, 110, 125, 150};
}

float theme_user_scale(const std::string& percent) {
    const int p = std::atoi(percent.c_str());
    return std::find(std::begin(kUserScales), std::end(kUserScales), p) != std::end(kUserScales) ? p / 100.0f : 1.0f;
}

std::vector<std::pair<std::string, std::string>> theme_user_scales() {
    std::vector<std::pair<std::string, std::string>> c;
    for (int p : kUserScales) c.push_back({std::to_string(p), std::to_string(p) + " %"});
    return c;
}

// The 2350 everyday Hangul syllables (KS X 1001), for names typed in the game.
const ImWchar kCommonHangul[] = {
    0xAC00, 0xAC01, 0xAC04, 0xAC07, 0xAC08, 0xAC09, 0xAC0A, 0xAC10, 0xAC11, 0xAC12, 0xAC13, 0xAC14,
    0xAC15, 0xAC16, 0xAC17, 0xAC19, 0xAC1A, 0xAC1B, 0xAC1C, 0xAC1D, 0xAC20, 0xAC24, 0xAC2C, 0xAC2D,
    0xAC2F, 0xAC30, 0xAC31, 0xAC38, 0xAC39, 0xAC3C, 0xAC40, 0xAC4B, 0xAC4D, 0xAC54, 0xAC58, 0xAC5C,
    0xAC70, 0xAC71, 0xAC74, 0xAC77, 0xAC78, 0xAC7A, 0xAC80, 0xAC81, 0xAC83, 0xAC84, 0xAC85, 0xAC86,
    0xAC89, 0xAC8A, 0xAC8B, 0xAC8C, 0xAC90, 0xAC94, 0xAC9C, 0xAC9D, 0xAC9F, 0xACA0, 0xACA1, 0xACA8,
    0xACA9, 0xACAA, 0xACAC, 0xACAF, 0xACB0, 0xACB8, 0xACB9, 0xACBB, 0xACBC, 0xACBD, 0xACC1, 0xACC4,
    0xACC8, 0xACCC, 0xACD5, 0xACD7, 0xACE0, 0xACE1, 0xACE4, 0xACE7, 0xACE8, 0xACEA, 0xACEC, 0xACEF,
    0xACF0, 0xACF1, 0xACF3, 0xACF5, 0xACF6, 0xACFC, 0xACFD, 0xAD00, 0xAD04, 0xAD06, 0xAD0C, 0xAD0D,
    0xAD0F, 0xAD11, 0xAD18, 0xAD1C, 0xAD20, 0xAD29, 0xAD2C, 0xAD2D, 0xAD34, 0xAD35, 0xAD38, 0xAD3C,
    0xAD44, 0xAD45, 0xAD47, 0xAD49, 0xAD50, 0xAD54, 0xAD58, 0xAD61, 0xAD63, 0xAD6C, 0xAD6D, 0xAD70,
    0xAD73, 0xAD74, 0xAD75, 0xAD76, 0xAD7B, 0xAD7C, 0xAD7D, 0xAD7F, 0xAD81, 0xAD82, 0xAD88, 0xAD89,
    0xAD8C, 0xAD90, 0xAD9C, 0xAD9D, 0xADA4, 0xADB7, 0xADC0, 0xADC1, 0xADC4, 0xADC8, 0xADD0, 0xADD1,
    0xADD3, 0xADDC, 0xADE0, 0xADE4, 0xADF8, 0xADF9, 0xADFC, 0xADFF, 0xAE00, 0xAE01, 0xAE08, 0xAE09,
    0xAE0B, 0xAE0D, 0xAE14, 0xAE30, 0xAE31, 0xAE34, 0xAE37, 0xAE38, 0xAE3A, 0xAE40, 0xAE41, 0xAE43,
    0xAE45, 0xAE46, 0xAE4A, 0xAE4C, 0xAE4D, 0xAE4E, 0xAE50, 0xAE54, 0xAE56, 0xAE5C, 0xAE5D, 0xAE5F,
    0xAE60, 0xAE61, 0xAE65, 0xAE68, 0xAE69, 0xAE6C, 0xAE70, 0xAE78, 0xAE79, 0xAE7B, 0xAE7C, 0xAE7D,
    0xAE84, 0xAE85, 0xAE8C, 0xAEBC, 0xAEBD, 0xAEBE, 0xAEC0, 0xAEC4, 0xAECC, 0xAECD, 0xAECF, 0xAED0,
    0xAED1, 0xAED8, 0xAED9, 0xAEDC, 0xAEE8, 0xAEEB, 0xAEED, 0xAEF4, 0xAEF8, 0xAEFC, 0xAF07, 0xAF08,
    0xAF0D, 0xAF10, 0xAF2C, 0xAF2D, 0xAF30, 0xAF32, 0xAF34, 0xAF3C, 0xAF3D, 0xAF3F, 0xAF41, 0xAF42,
    0xAF43, 0xAF48, 0xAF49, 0xAF50, 0xAF5C, 0xAF5D, 0xAF64, 0xAF65, 0xAF79, 0xAF80, 0xAF84, 0xAF88,
    0xAF90, 0xAF91, 0xAF95, 0xAF9C, 0xAFB8, 0xAFB9, 0xAFBC, 0xAFC0, 0xAFC7, 0xAFC8, 0xAFC9, 0xAFCB,
    0xAFCD, 0xAFCE, 0xAFD4, 0xAFDC, 0xAFE8, 0xAFE9, 0xAFF0, 0xAFF1, 0xAFF4, 0xAFF8, 0xB000, 0xB001,
    0xB004, 0xB00C, 0xB010, 0xB014, 0xB01C, 0xB01D, 0xB028, 0xB044, 0xB045, 0xB048, 0xB04A, 0xB04C,
    0xB04E, 0xB053, 0xB054, 0xB055, 0xB057, 0xB059, 0xB05D, 0xB07C, 0xB07D, 0xB080, 0xB084, 0xB08C,
    0xB08D, 0xB08F, 0xB091, 0xB098, 0xB099, 0xB09A, 0xB09C, 0xB09F, 0xB0A0, 0xB0A1, 0xB0A2, 0xB0A8,
    0xB0A9, 0xB0AB, 0xB0AC, 0xB0AD, 0xB0AE, 0xB0AF, 0xB0B1, 0xB0B3, 0xB0B4, 0xB0B5, 0xB0B8, 0xB0BC,
    0xB0C4, 0xB0C5, 0xB0C7, 0xB0C8, 0xB0C9, 0xB0D0, 0xB0D1, 0xB0D4, 0xB0D8, 0xB0E0, 0xB0E5, 0xB108,
    0xB109, 0xB10B, 0xB10C, 0xB110, 0xB112, 0xB113, 0xB118, 0xB119, 0xB11B, 0xB11C, 0xB11D, 0xB123,
    0xB124, 0xB125, 0xB128, 0xB12C, 0xB134, 0xB135, 0xB137, 0xB138, 0xB139, 0xB140, 0xB141, 0xB144,
    0xB148, 0xB150, 0xB151, 0xB154, 0xB155, 0xB158, 0xB15C, 0xB160, 0xB178, 0xB179, 0xB17C, 0xB180,
    0xB182, 0xB188, 0xB189, 0xB18B, 0xB18D, 0xB192, 0xB193, 0xB194, 0xB198, 0xB19C, 0xB1A8, 0xB1CC,
    0xB1D0, 0xB1D4, 0xB1DC, 0xB1DD, 0xB1DF, 0xB1E8, 0xB1E9, 0xB1EC, 0xB1F0, 0xB1F9, 0xB1FB, 0xB1FD,
    0xB204, 0xB205, 0xB208, 0xB20B, 0xB20C, 0xB214, 0xB215, 0xB217, 0xB219, 0xB220, 0xB234, 0xB23C,
    0xB258, 0xB25C, 0xB260, 0xB268, 0xB269, 0xB274, 0xB275, 0xB27C, 0xB284, 0xB285, 0xB289, 0xB290,
    0xB291, 0xB294, 0xB298, 0xB299, 0xB29A, 0xB2A0, 0xB2A1, 0xB2A3, 0xB2A5, 0xB2A6, 0xB2AA, 0xB2AC,
    0xB2B0, 0xB2B4, 0xB2C8, 0xB2C9, 0xB2CC, 0xB2D0, 0xB2D2, 0xB2D8, 0xB2D9, 0xB2DB, 0xB2DD, 0xB2E2,
    0xB2E4, 0xB2E5, 0xB2E6, 0xB2E8, 0xB2EB, 0xB2EC, 0xB2ED, 0xB2EE, 0xB2EF, 0xB2F3, 0xB2F4, 0xB2F5,
    0xB2F7, 0xB2F8, 0xB2F9, 0xB2FA, 0xB2FB, 0xB2FF, 0xB300, 0xB301, 0xB304, 0xB308, 0xB310, 0xB311,
    0xB313, 0xB314, 0xB315, 0xB31C, 0xB354, 0xB355, 0xB356, 0xB358, 0xB35B, 0xB35C, 0xB35E, 0xB35F,
    0xB364, 0xB365, 0xB367, 0xB369, 0xB36B, 0xB36E, 0xB370, 0xB371, 0xB374, 0xB378, 0xB380, 0xB381,
    0xB383, 0xB384, 0xB385, 0xB38C, 0xB390, 0xB394, 0xB3A0, 0xB3A1, 0xB3A8, 0xB3AC, 0xB3C4, 0xB3C5,
    0xB3C8, 0xB3CB, 0xB3CC, 0xB3CE, 0xB3D0, 0xB3D4, 0xB3D5, 0xB3D7, 0xB3D9, 0xB3DB, 0xB3DD, 0xB3E0,
    0xB3E4, 0xB3E8, 0xB3FC, 0xB410, 0xB418, 0xB41C, 0xB420, 0xB428, 0xB429, 0xB42B, 0xB434, 0xB450,
    0xB451, 0xB454, 0xB458, 0xB460, 0xB461, 0xB463, 0xB465, 0xB46C, 0xB480, 0xB488, 0xB49D, 0xB4A4,
    0xB4A8, 0xB4AC, 0xB4B5, 0xB4B7, 0xB4B9, 0xB4C0, 0xB4C4, 0xB4C8, 0xB4D0, 0xB4D5, 0xB4DC, 0xB4DD,
    0xB4E0, 0xB4E3, 0xB4E4, 0xB4E6, 0xB4EC, 0xB4ED, 0xB4EF, 0xB4F1, 0xB4F8, 0xB514, 0xB515, 0xB518,
    0xB51B, 0xB51C, 0xB524, 0xB525, 0xB527, 0xB528, 0xB529, 0xB52A, 0xB530, 0xB531, 0xB534, 0xB538,
    0xB540, 0xB541, 0xB543, 0xB544, 0xB545, 0xB54B, 0xB54C, 0xB54D, 0xB550, 0xB554, 0xB55C, 0xB55D,
    0xB55F, 0xB560, 0xB561, 0xB5A0, 0xB5A1, 0xB5A4, 0xB5A8, 0xB5AA, 0xB5AB, 0xB5B0, 0xB5B1, 0xB5B3,
    0xB5B4, 0xB5B5, 0xB5BB, 0xB5BC, 0xB5BD, 0xB5C0, 0xB5C4, 0xB5CC, 0xB5CD, 0xB5CF, 0xB5D0, 0xB5D1,
    0xB5D8, 0xB5EC, 0xB610, 0xB611, 0xB614, 0xB618, 0xB625, 0xB62C, 0xB634, 0xB648, 0xB664, 0xB668,
    0xB69C, 0xB69D, 0xB6A0, 0xB6A4, 0xB6AB, 0xB6AC, 0xB6B1, 0xB6D4, 0xB6F0, 0xB6F4, 0xB6F8, 0xB700,
    0xB701, 0xB705, 0xB728, 0xB729, 0xB72C, 0xB72F, 0xB730, 0xB738, 0xB739, 0xB73B, 0xB744, 0xB748,
    0xB74C, 0xB754, 0xB755, 0xB760, 0xB764, 0xB768, 0xB770, 0xB771, 0xB773, 0xB775, 0xB77C, 0xB77D,
    0xB780, 0xB784, 0xB78C, 0xB78D, 0xB78F, 0xB790, 0xB791, 0xB792, 0xB796, 0xB797, 0xB798, 0xB799,
    0xB79C, 0xB7A0, 0xB7A8, 0xB7A9, 0xB7AB, 0xB7AC, 0xB7AD, 0xB7B4, 0xB7B5, 0xB7B8, 0xB7C7, 0xB7C9,
    0xB7EC, 0xB7ED, 0xB7F0, 0xB7F4, 0xB7FC, 0xB7FD, 0xB7FF, 0xB800, 0xB801, 0xB807, 0xB808, 0xB809,
    0xB80C, 0xB810, 0xB818, 0xB819, 0xB81B, 0xB81D, 0xB824, 0xB825, 0xB828, 0xB82C, 0xB834, 0xB835,
    0xB837, 0xB838, 0xB839, 0xB840, 0xB844, 0xB851, 0xB853, 0xB85C, 0xB85D, 0xB860, 0xB864, 0xB86C,
    0xB86D, 0xB86F, 0xB871, 0xB878, 0xB87C, 0xB88D, 0xB8A8, 0xB8B0, 0xB8B4, 0xB8B8, 0xB8C0, 0xB8C1,
    0xB8C3, 0xB8C5, 0xB8CC, 0xB8D0, 0xB8D4, 0xB8DD, 0xB8DF, 0xB8E1, 0xB8E8, 0xB8E9, 0xB8EC, 0xB8F0,
    0xB8F8, 0xB8F9, 0xB8FB, 0xB8FD, 0xB904, 0xB918, 0xB920, 0xB93C, 0xB93D, 0xB940, 0xB944, 0xB94C,
    0xB94F, 0xB951, 0xB958, 0xB959, 0xB95C, 0xB960, 0xB968, 0xB969, 0xB96B, 0xB96D, 0xB974, 0xB975,
    0xB978, 0xB97C, 0xB984, 0xB985, 0xB987, 0xB989, 0xB98A, 0xB98D, 0xB98E, 0xB9AC, 0xB9AD, 0xB9B0,
    0xB9B4, 0xB9BC, 0xB9BD, 0xB9BF, 0xB9C1, 0xB9C8, 0xB9C9, 0xB9CC, 0xB9CE, 0xB9CF, 0xB9D0, 0xB9D1,
    0xB9D2, 0xB9D8, 0xB9D9, 0xB9DB, 0xB9DD, 0xB9DE, 0xB9E1, 0xB9E3, 0xB9E4, 0xB9E5, 0xB9E8, 0xB9EC,
    0xB9F4, 0xB9F5, 0xB9F7, 0xB9F8, 0xB9F9, 0xB9FA, 0xBA00, 0xBA01, 0xBA08, 0xBA15, 0xBA38, 0xBA39,
    0xBA3C, 0xBA40, 0xBA42, 0xBA48, 0xBA49, 0xBA4B, 0xBA4D, 0xBA4E, 0xBA53, 0xBA54, 0xBA55, 0xBA58,
    0xBA5C, 0xBA64, 0xBA65, 0xBA67, 0xBA68, 0xBA69, 0xBA70, 0xBA71, 0xBA74, 0xBA78, 0xBA83, 0xBA84,
    0xBA85, 0xBA87, 0xBA8C, 0xBAA8, 0xBAA9, 0xBAAB, 0xBAAC, 0xBAB0, 0xBAB2, 0xBAB8, 0xBAB9, 0xBABB,
    0xBABD, 0xBAC4, 0xBAC8, 0xBAD8, 0xBAD9, 0xBAFC, 0xBB00, 0xBB04, 0xBB0D, 0xBB0F, 0xBB11, 0xBB18,
    0xBB1C, 0xBB20, 0xBB29, 0xBB2B, 0xBB34, 0xBB35, 0xBB36, 0xBB38, 0xBB3B, 0xBB3C, 0xBB3D, 0xBB3E,
    0xBB44, 0xBB45, 0xBB47, 0xBB49, 0xBB4D, 0xBB4F, 0xBB50, 0xBB54, 0xBB58, 0xBB61, 0xBB63, 0xBB6C,
    0xBB88, 0xBB8C, 0xBB90, 0xBBA4, 0xBBA8, 0xBBAC, 0xBBB4, 0xBBB7, 0xBBC0, 0xBBC4, 0xBBC8, 0xBBD0,
    0xBBD3, 0xBBF8, 0xBBF9, 0xBBFC, 0xBBFF, 0xBC00, 0xBC02, 0xBC08, 0xBC09, 0xBC0B, 0xBC0C, 0xBC0D,
    0xBC0F, 0xBC11, 0xBC14, 0xBC15, 0xBC16, 0xBC17, 0xBC18, 0xBC1B, 0xBC1C, 0xBC1D, 0xBC1E, 0xBC1F,
    0xBC24, 0xBC25, 0xBC27, 0xBC29, 0xBC2D, 0xBC30, 0xBC31, 0xBC34, 0xBC38, 0xBC40, 0xBC41, 0xBC43,
    0xBC44, 0xBC45, 0xBC49, 0xBC4C, 0xBC4D, 0xBC50, 0xBC5D, 0xBC84, 0xBC85, 0xBC88, 0xBC8B, 0xBC8C,
    0xBC8E, 0xBC94, 0xBC95, 0xBC97, 0xBC99, 0xBC9A, 0xBCA0, 0xBCA1, 0xBCA4, 0xBCA7, 0xBCA8, 0xBCB0,
    0xBCB1, 0xBCB3, 0xBCB4, 0xBCB5, 0xBCBC, 0xBCBD, 0xBCC0, 0xBCC4, 0xBCCD, 0xBCCF, 0xBCD0, 0xBCD1,
    0xBCD5, 0xBCD8, 0xBCDC, 0xBCF4, 0xBCF5, 0xBCF6, 0xBCF8, 0xBCFC, 0xBD04, 0xBD05, 0xBD07, 0xBD09,
    0xBD10, 0xBD14, 0xBD24, 0xBD2C, 0xBD40, 0xBD48, 0xBD49, 0xBD4C, 0xBD50, 0xBD58, 0xBD59, 0xBD64,
    0xBD68, 0xBD80, 0xBD81, 0xBD84, 0xBD87, 0xBD88, 0xBD89, 0xBD8A, 0xBD90, 0xBD91, 0xBD93, 0xBD95,
    0xBD99, 0xBD9A, 0xBD9C, 0xBDA4, 0xBDB0, 0xBDB8, 0xBDD4, 0xBDD5, 0xBDD8, 0xBDDC, 0xBDE9, 0xBDF0,
    0xBDF4, 0xBDF8, 0xBE00, 0xBE03, 0xBE05, 0xBE0C, 0xBE0D, 0xBE10, 0xBE14, 0xBE1C, 0xBE1D, 0xBE1F,
    0xBE44, 0xBE45, 0xBE48, 0xBE4C, 0xBE4E, 0xBE54, 0xBE55, 0xBE57, 0xBE59, 0xBE5A, 0xBE5B, 0xBE60,
    0xBE61, 0xBE64, 0xBE68, 0xBE6A, 0xBE70, 0xBE71, 0xBE73, 0xBE74, 0xBE75, 0xBE7B, 0xBE7C, 0xBE7D,
    0xBE80, 0xBE84, 0xBE8C, 0xBE8D, 0xBE8F, 0xBE90, 0xBE91, 0xBE98, 0xBE99, 0xBEA8, 0xBED0, 0xBED1,
    0xBED4, 0xBED7, 0xBED8, 0xBEE0, 0xBEE3, 0xBEE4, 0xBEE5, 0xBEEC, 0xBF01, 0xBF08, 0xBF09, 0xBF18,
    0xBF19, 0xBF1B, 0xBF1C, 0xBF1D, 0xBF40, 0xBF41, 0xBF44, 0xBF48, 0xBF50, 0xBF51, 0xBF55, 0xBF94,
    0xBFB0, 0xBFC5, 0xBFCC, 0xBFCD, 0xBFD0, 0xBFD4, 0xBFDC, 0xBFDF, 0xBFE1, 0xC03C, 0xC051, 0xC058,
    0xC05C, 0xC060, 0xC068, 0xC069, 0xC090, 0xC091, 0xC094, 0xC098, 0xC0A0, 0xC0A1, 0xC0A3, 0xC0A5,
    0xC0AC, 0xC0AD, 0xC0AF, 0xC0B0, 0xC0B3, 0xC0B4, 0xC0B5, 0xC0B6, 0xC0BC, 0xC0BD, 0xC0BF, 0xC0C0,
    0xC0C1, 0xC0C5, 0xC0C8, 0xC0C9, 0xC0CC, 0xC0D0, 0xC0D8, 0xC0D9, 0xC0DB, 0xC0DC, 0xC0DD, 0xC0E4,
    0xC0E5, 0xC0E8, 0xC0EC, 0xC0F4, 0xC0F5, 0xC0F7, 0xC0F9, 0xC100, 0xC104, 0xC108, 0xC110, 0xC115,
    0xC11C, 0xC11D, 0xC11E, 0xC11F, 0xC120, 0xC123, 0xC124, 0xC126, 0xC127, 0xC12C, 0xC12D, 0xC12F,
    0xC130, 0xC131, 0xC136, 0xC138, 0xC139, 0xC13C, 0xC140, 0xC148, 0xC149, 0xC14B, 0xC14C, 0xC14D,
    0xC154, 0xC155, 0xC158, 0xC15C, 0xC164, 0xC165, 0xC167, 0xC168, 0xC169, 0xC170, 0xC174, 0xC178,
    0xC185, 0xC18C, 0xC18D, 0xC18E, 0xC190, 0xC194, 0xC196, 0xC19C, 0xC19D, 0xC19F, 0xC1A1, 0xC1A5,
    0xC1A8, 0xC1A9, 0xC1AC, 0xC1B0, 0xC1BD, 0xC1C4, 0xC1C8, 0xC1CC, 0xC1D4, 0xC1D7, 0xC1D8, 0xC1E0,
    0xC1E4, 0xC1E8, 0xC1F0, 0xC1F1, 0xC1F3, 0xC1FC, 0xC1FD, 0xC200, 0xC204, 0xC20C, 0xC20D, 0xC20F,
    0xC211, 0xC218, 0xC219, 0xC21C, 0xC21F, 0xC220, 0xC228, 0xC229, 0xC22B, 0xC22D, 0xC22F, 0xC231,
    0xC232, 0xC234, 0xC248, 0xC250, 0xC251, 0xC254, 0xC258, 0xC260, 0xC265, 0xC26C, 0xC26D, 0xC270,
    0xC274, 0xC27C, 0xC27D, 0xC27F, 0xC281, 0xC288, 0xC289, 0xC290, 0xC298, 0xC29B, 0xC29D, 0xC2A4,
    0xC2A5, 0xC2A8, 0xC2AC, 0xC2AD, 0xC2B4, 0xC2B5, 0xC2B7, 0xC2B9, 0xC2DC, 0xC2DD, 0xC2E0, 0xC2E3,
    0xC2E4, 0xC2EB, 0xC2EC, 0xC2ED, 0xC2EF, 0xC2F1, 0xC2F6, 0xC2F8, 0xC2F9, 0xC2FB, 0xC2FC, 0xC300,
    0xC308, 0xC309, 0xC30C, 0xC30D, 0xC313, 0xC314, 0xC315, 0xC318, 0xC31C, 0xC324, 0xC325, 0xC328,
    0xC329, 0xC345, 0xC368, 0xC369, 0xC36C, 0xC370, 0xC372, 0xC378, 0xC379, 0xC37C, 0xC37D, 0xC384,
    0xC388, 0xC38C, 0xC3C0, 0xC3D8, 0xC3D9, 0xC3DC, 0xC3DF, 0xC3E0, 0xC3E2, 0xC3E8, 0xC3E9, 0xC3ED,
    0xC3F4, 0xC3F5, 0xC3F8, 0xC408, 0xC410, 0xC424, 0xC42C, 0xC430, 0xC434, 0xC43C, 0xC43D, 0xC448,
    0xC464, 0xC465, 0xC468, 0xC46C, 0xC474, 0xC475, 0xC479, 0xC480, 0xC494, 0xC49C, 0xC4B8, 0xC4BC,
    0xC4E9, 0xC4F0, 0xC4F1, 0xC4F4, 0xC4F8, 0xC4FA, 0xC4FF, 0xC500, 0xC501, 0xC50C, 0xC510, 0xC514,
    0xC51C, 0xC528, 0xC529, 0xC52C, 0xC530, 0xC538, 0xC539, 0xC53B, 0xC53D, 0xC544, 0xC545, 0xC548,
    0xC549, 0xC54A, 0xC54C, 0xC54D, 0xC54E, 0xC553, 0xC554, 0xC555, 0xC557, 0xC558, 0xC559, 0xC55D,
    0xC55E, 0xC560, 0xC561, 0xC564, 0xC568, 0xC570, 0xC571, 0xC573, 0xC574, 0xC575, 0xC57C, 0xC57D,
    0xC580, 0xC584, 0xC587, 0xC58C, 0xC58D, 0xC58F, 0xC591, 0xC595, 0xC597, 0xC598, 0xC59C, 0xC5A0,
    0xC5A9, 0xC5B4, 0xC5B5, 0xC5B8, 0xC5B9, 0xC5BB, 0xC5BC, 0xC5BD, 0xC5BE, 0xC5C4, 0xC5C5, 0xC5C6,
    0xC5C7, 0xC5C8, 0xC5C9, 0xC5CA, 0xC5CC, 0xC5CE, 0xC5D0, 0xC5D1, 0xC5D4, 0xC5D8, 0xC5E0, 0xC5E1,
    0xC5E3, 0xC5E5, 0xC5EC, 0xC5ED, 0xC5EE, 0xC5F0, 0xC5F4, 0xC5F6, 0xC5F7, 0xC5FC, 0xC5FD, 0xC5FE,
    0xC5FF, 0xC600, 0xC601, 0xC605, 0xC606, 0xC607, 0xC608, 0xC60C, 0xC610, 0xC618, 0xC619, 0xC61B,
    0xC61C, 0xC624, 0xC625, 0xC628, 0xC62C, 0xC62D, 0xC62E, 0xC630, 0xC633, 0xC634, 0xC635, 0xC637,
    0xC639, 0xC63B, 0xC640, 0xC641, 0xC644, 0xC648, 0xC650, 0xC651, 0xC653, 0xC654, 0xC655, 0xC65C,
    0xC65D, 0xC660, 0xC66C, 0xC66F, 0xC671, 0xC678, 0xC679, 0xC67C, 0xC680, 0xC688, 0xC689, 0xC68B,
    0xC68D, 0xC694, 0xC695, 0xC698, 0xC69C, 0xC6A4, 0xC6A5, 0xC6A7, 0xC6A9, 0xC6B0, 0xC6B1, 0xC6B4,
    0xC6B8, 0xC6B9, 0xC6BA, 0xC6C0, 0xC6C1, 0xC6C3, 0xC6C5, 0xC6CC, 0xC6CD, 0xC6D0, 0xC6D4, 0xC6DC,
    0xC6DD, 0xC6E0, 0xC6E1, 0xC6E8, 0xC6E9, 0xC6EC, 0xC6F0, 0xC6F8, 0xC6F9, 0xC6FD, 0xC704, 0xC705,
    0xC708, 0xC70C, 0xC714, 0xC715, 0xC717, 0xC719, 0xC720, 0xC721, 0xC724, 0xC728, 0xC730, 0xC731,
    0xC733, 0xC735, 0xC737, 0xC73C, 0xC73D, 0xC740, 0xC744, 0xC74A, 0xC74C, 0xC74D, 0xC74F, 0xC751,
    0xC752, 0xC753, 0xC754, 0xC755, 0xC756, 0xC757, 0xC758, 0xC75C, 0xC760, 0xC768, 0xC76B, 0xC774,
    0xC775, 0xC778, 0xC77C, 0xC77D, 0xC77E, 0xC783, 0xC784, 0xC785, 0xC787, 0xC788, 0xC789, 0xC78A,
    0xC78E, 0xC790, 0xC791, 0xC794, 0xC796, 0xC797, 0xC798, 0xC79A, 0xC7A0, 0xC7A1, 0xC7A3, 0xC7A4,
    0xC7A5, 0xC7A6, 0xC7AC, 0xC7AD, 0xC7B0, 0xC7B4, 0xC7BC, 0xC7BD, 0xC7BF, 0xC7C0, 0xC7C1, 0xC7C8,
    0xC7C9, 0xC7CC, 0xC7CE, 0xC7D0, 0xC7D8, 0xC7DD, 0xC7E4, 0xC7E8, 0xC7EC, 0xC800, 0xC801, 0xC804,
    0xC808, 0xC80A, 0xC810, 0xC811, 0xC813, 0xC815, 0xC816, 0xC81C, 0xC81D, 0xC820, 0xC824, 0xC82C,
    0xC82D, 0xC82F, 0xC831, 0xC838, 0xC83C, 0xC840, 0xC848, 0xC849, 0xC84C, 0xC84D, 0xC854, 0xC870,
    0xC871, 0xC874, 0xC878, 0xC87A, 0xC880, 0xC881, 0xC883, 0xC885, 0xC886, 0xC887, 0xC88B, 0xC88C,
    0xC88D, 0xC894, 0xC89D, 0xC89F, 0xC8A1, 0xC8A8, 0xC8BC, 0xC8BD, 0xC8C4, 0xC8C8, 0xC8CC, 0xC8D4,
    0xC8D5, 0xC8D7, 0xC8D9, 0xC8E0, 0xC8E1, 0xC8E4, 0xC8F5, 0xC8FC, 0xC8FD, 0xC900, 0xC904, 0xC905,
    0xC906, 0xC90C, 0xC90D, 0xC90F, 0xC911, 0xC918, 0xC92C, 0xC934, 0xC950, 0xC951, 0xC954, 0xC958,
    0xC960, 0xC961, 0xC963, 0xC96C, 0xC970, 0xC974, 0xC97C, 0xC988, 0xC989, 0xC98C, 0xC990, 0xC998,
    0xC999, 0xC99B, 0xC99D, 0xC9C0, 0xC9C1, 0xC9C4, 0xC9C7, 0xC9C8, 0xC9CA, 0xC9D0, 0xC9D1, 0xC9D3,
    0xC9D5, 0xC9D6, 0xC9D9, 0xC9DA, 0xC9DC, 0xC9DD, 0xC9E0, 0xC9E2, 0xC9E4, 0xC9E7, 0xC9EC, 0xC9ED,
    0xC9EF, 0xC9F0, 0xC9F1, 0xC9F8, 0xC9F9, 0xC9FC, 0xCA00, 0xCA08, 0xCA09, 0xCA0B, 0xCA0C, 0xCA0D,
    0xCA14, 0xCA18, 0xCA29, 0xCA4C, 0xCA4D, 0xCA50, 0xCA54, 0xCA5C, 0xCA5D, 0xCA5F, 0xCA60, 0xCA61,
    0xCA68, 0xCA7D, 0xCA84, 0xCA98, 0xCABC, 0xCABD, 0xCAC0, 0xCAC4, 0xCACC, 0xCACD, 0xCACF, 0xCAD1,
    0xCAD3, 0xCAD8, 0xCAD9, 0xCAE0, 0xCAEC, 0xCAF4, 0xCB08, 0xCB10, 0xCB14, 0xCB18, 0xCB20, 0xCB21,
    0xCB41, 0xCB48, 0xCB49, 0xCB4C, 0xCB50, 0xCB58, 0xCB59, 0xCB5D, 0xCB64, 0xCB78, 0xCB79, 0xCB9C,
    0xCBB8, 0xCBD4, 0xCBE4, 0xCBE7, 0xCBE9, 0xCC0C, 0xCC0D, 0xCC10, 0xCC14, 0xCC1C, 0xCC1D, 0xCC21,
    0xCC22, 0xCC27, 0xCC28, 0xCC29, 0xCC2C, 0xCC2E, 0xCC30, 0xCC38, 0xCC39, 0xCC3B, 0xCC3C, 0xCC3D,
    0xCC3E, 0xCC44, 0xCC45, 0xCC48, 0xCC4C, 0xCC54, 0xCC55, 0xCC57, 0xCC58, 0xCC59, 0xCC60, 0xCC64,
    0xCC66, 0xCC68, 0xCC70, 0xCC75, 0xCC98, 0xCC99, 0xCC9C, 0xCCA0, 0xCCA8, 0xCCA9, 0xCCAB, 0xCCAC,
    0xCCAD, 0xCCB4, 0xCCB5, 0xCCB8, 0xCCBC, 0xCCC4, 0xCCC5, 0xCCC7, 0xCCC9, 0xCCD0, 0xCCD4, 0xCCE4,
    0xCCEC, 0xCCF0, 0xCD01, 0xCD08, 0xCD09, 0xCD0C, 0xCD10, 0xCD18, 0xCD19, 0xCD1B, 0xCD1D, 0xCD24,
    0xCD28, 0xCD2C, 0xCD39, 0xCD5C, 0xCD60, 0xCD64, 0xCD6C, 0xCD6D, 0xCD6F, 0xCD71, 0xCD78, 0xCD88,
    0xCD94, 0xCD95, 0xCD98, 0xCD9C, 0xCDA4, 0xCDA5, 0xCDA7, 0xCDA9, 0xCDB0, 0xCDC4, 0xCDCC, 0xCDD0,
    0xCDE8, 0xCDEC, 0xCDF0, 0xCDF8, 0xCDF9, 0xCDFB, 0xCDFD, 0xCE04, 0xCE08, 0xCE0C, 0xCE14, 0xCE19,
    0xCE20, 0xCE21, 0xCE24, 0xCE28, 0xCE30, 0xCE31, 0xCE33, 0xCE35, 0xCE58, 0xCE59, 0xCE5C, 0xCE5F,
    0xCE60, 0xCE61, 0xCE68, 0xCE69, 0xCE6B, 0xCE6D, 0xCE74, 0xCE75, 0xCE78, 0xCE7C, 0xCE84, 0xCE85,
    0xCE87, 0xCE89, 0xCE90, 0xCE91, 0xCE94, 0xCE98, 0xCEA0, 0xCEA1, 0xCEA3, 0xCEA4, 0xCEA5, 0xCEAC,
    0xCEAD, 0xCEC1, 0xCEE4, 0xCEE5, 0xCEE8, 0xCEEB, 0xCEEC, 0xCEF4, 0xCEF5, 0xCEF7, 0xCEF8, 0xCEF9,
    0xCF00, 0xCF01, 0xCF04, 0xCF08, 0xCF10, 0xCF11, 0xCF13, 0xCF15, 0xCF1C, 0xCF20, 0xCF24, 0xCF2C,
    0xCF2D, 0xCF2F, 0xCF30, 0xCF31, 0xCF38, 0xCF54, 0xCF55, 0xCF58, 0xCF5C, 0xCF64, 0xCF65, 0xCF67,
    0xCF69, 0xCF70, 0xCF71, 0xCF74, 0xCF78, 0xCF80, 0xCF85, 0xCF8C, 0xCFA1, 0xCFA8, 0xCFB0, 0xCFC4,
    0xCFE0, 0xCFE1, 0xCFE4, 0xCFE8, 0xCFF0, 0xCFF1, 0xCFF3, 0xCFF5, 0xCFFC, 0xD000, 0xD004, 0xD011,
    0xD018, 0xD02D, 0xD034, 0xD035, 0xD038, 0xD03C, 0xD044, 0xD045, 0xD047, 0xD049, 0xD050, 0xD054,
    0xD058, 0xD060, 0xD06C, 0xD06D, 0xD070, 0xD074, 0xD07C, 0xD07D, 0xD081, 0xD0A4, 0xD0A5, 0xD0A8,
    0xD0AC, 0xD0B4, 0xD0B5, 0xD0B7, 0xD0B9, 0xD0C0, 0xD0C1, 0xD0C4, 0xD0C8, 0xD0C9, 0xD0D0, 0xD0D1,
    0xD0D3, 0xD0D4, 0xD0D5, 0xD0DC, 0xD0DD, 0xD0E0, 0xD0E4, 0xD0EC, 0xD0ED, 0xD0EF, 0xD0F0, 0xD0F1,
    0xD0F8, 0xD10D, 0xD130, 0xD131, 0xD134, 0xD138, 0xD13A, 0xD140, 0xD141, 0xD143, 0xD144, 0xD145,
    0xD14C, 0xD14D, 0xD150, 0xD154, 0xD15C, 0xD15D, 0xD15F, 0xD161, 0xD168, 0xD16C, 0xD17C, 0xD184,
    0xD188, 0xD1A0, 0xD1A1, 0xD1A4, 0xD1A8, 0xD1B0, 0xD1B1, 0xD1B3, 0xD1B5, 0xD1BA, 0xD1BC, 0xD1C0,
    0xD1D8, 0xD1F4, 0xD1F8, 0xD207, 0xD209, 0xD210, 0xD22C, 0xD22D, 0xD230, 0xD234, 0xD23C, 0xD23D,
    0xD23F, 0xD241, 0xD248, 0xD25C, 0xD264, 0xD280, 0xD281, 0xD284, 0xD288, 0xD290, 0xD291, 0xD295,
    0xD29C, 0xD2A0, 0xD2A4, 0xD2AC, 0xD2B1, 0xD2B8, 0xD2B9, 0xD2BC, 0xD2BF, 0xD2C0, 0xD2C2, 0xD2C8,
    0xD2C9, 0xD2CB, 0xD2D4, 0xD2D8, 0xD2DC, 0xD2E4, 0xD2E5, 0xD2F0, 0xD2F1, 0xD2F4, 0xD2F8, 0xD300,
    0xD301, 0xD303, 0xD305, 0xD30C, 0xD30D, 0xD30E, 0xD310, 0xD314, 0xD316, 0xD31C, 0xD31D, 0xD31F,
    0xD320, 0xD321, 0xD325, 0xD328, 0xD329, 0xD32C, 0xD330, 0xD338, 0xD339, 0xD33B, 0xD33C, 0xD33D,
    0xD344, 0xD345, 0xD37C, 0xD37D, 0xD380, 0xD384, 0xD38C, 0xD38D, 0xD38F, 0xD390, 0xD391, 0xD398,
    0xD399, 0xD39C, 0xD3A0, 0xD3A8, 0xD3A9, 0xD3AB, 0xD3AD, 0xD3B4, 0xD3B8, 0xD3BC, 0xD3C4, 0xD3C5,
    0xD3C8, 0xD3C9, 0xD3D0, 0xD3D8, 0xD3E1, 0xD3E3, 0xD3EC, 0xD3ED, 0xD3F0, 0xD3F4, 0xD3FC, 0xD3FD,
    0xD3FF, 0xD401, 0xD408, 0xD41D, 0xD440, 0xD444, 0xD45C, 0xD460, 0xD464, 0xD46D, 0xD46F, 0xD478,
    0xD479, 0xD47C, 0xD47F, 0xD480, 0xD482, 0xD488, 0xD489, 0xD48B, 0xD48D, 0xD494, 0xD4A9, 0xD4CC,
    0xD4D0, 0xD4D4, 0xD4DC, 0xD4DF, 0xD4E8, 0xD4EC, 0xD4F0, 0xD4F8, 0xD4FB, 0xD4FD, 0xD504, 0xD508,
    0xD50C, 0xD514, 0xD515, 0xD517, 0xD53C, 0xD53D, 0xD540, 0xD544, 0xD54C, 0xD54D, 0xD54F, 0xD551,
    0xD558, 0xD559, 0xD55C, 0xD560, 0xD565, 0xD568, 0xD569, 0xD56B, 0xD56D, 0xD574, 0xD575, 0xD578,
    0xD57C, 0xD584, 0xD585, 0xD587, 0xD588, 0xD589, 0xD590, 0xD5A5, 0xD5C8, 0xD5C9, 0xD5CC, 0xD5D0,
    0xD5D2, 0xD5D8, 0xD5D9, 0xD5DB, 0xD5DD, 0xD5E4, 0xD5E5, 0xD5E8, 0xD5EC, 0xD5F4, 0xD5F5, 0xD5F7,
    0xD5F9, 0xD600, 0xD601, 0xD604, 0xD608, 0xD610, 0xD611, 0xD613, 0xD614, 0xD615, 0xD61C, 0xD620,
    0xD624, 0xD62D, 0xD638, 0xD639, 0xD63C, 0xD640, 0xD645, 0xD648, 0xD649, 0xD64B, 0xD64D, 0xD651,
    0xD654, 0xD655, 0xD658, 0xD65C, 0xD667, 0xD669, 0xD670, 0xD671, 0xD674, 0xD683, 0xD685, 0xD68C,
    0xD68D, 0xD690, 0xD694, 0xD69D, 0xD69F, 0xD6A1, 0xD6A8, 0xD6AC, 0xD6B0, 0xD6B9, 0xD6BB, 0xD6C4,
    0xD6C5, 0xD6C8, 0xD6CC, 0xD6D1, 0xD6D4, 0xD6D7, 0xD6D9, 0xD6E0, 0xD6E4, 0xD6E8, 0xD6F0, 0xD6F5,
    0xD6FC, 0xD6FD, 0xD700, 0xD704, 0xD711, 0xD718, 0xD719, 0xD71C, 0xD720, 0xD728, 0xD729, 0xD72B,
    0xD72D, 0xD734, 0xD735, 0xD738, 0xD73C, 0xD744, 0xD747, 0xD749, 0xD750, 0xD751, 0xD754, 0xD756,
    0xD757, 0xD758, 0xD759, 0xD760, 0xD761, 0xD763, 0xD765, 0xD769, 0xD76C, 0xD770, 0xD774, 0xD77C,
    0xD77D, 0xD781, 0xD788, 0xD789, 0xD78C, 0xD790, 0xD798, 0xD799, 0xD79B, 0xD79D,
};

ThemeFonts theme_build_fonts(float scale, const std::string& user_font) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    const std::string& lang = ui_language();
    bool cjk = lang == "ja" || lang == "ko" || lang == "zh-CN" || lang == "zh-TW";
    // The CJK font is merged in every language: in full for ja/ko/zh, else only for the languages' own names in the
    // language lists (日本語, 한국어, 中文).
    int cjk_index = 0;
    std::string latin = find_font(false, user_font), cover = find_cover_font(latin);
    std::string extra = find_cjk_font(lang, user_font, &cjk_index);
    bool embed = extra.empty();  // no system face stb can draw; the Noto subset compiled into the app
    static ImVector<ImWchar> ranges;  // Latin + Latin-1/Extended + Cyrillic + general punctuation + arrows/dashes
    ranges.clear();
    ImFontGlyphRangesBuilder rb;
    rb.AddRanges(io.Fonts->GetGlyphRangesDefault());
    rb.AddRanges(io.Fonts->GetGlyphRangesCyrillic());
    static const ImWchar more[] = {0x0100, 0x024F, 0x2000, 0x206F, 0x2190, 0x21FF, 0x2212, 0x2212, 0x25A0, 0x25FF, 0};
    rb.AddRanges(more);
    rb.BuildRanges(&ranges);
    static ImVector<ImWchar> cjk_ranges;
    // `whole`: the language's full list too, not only the characters of the menu's own strings.
    auto build_cjk_ranges = [&](bool whole) {
        cjk_ranges.clear();
        ImFontGlyphRangesBuilder cb;
        if (cjk) {
            // ChineseFull is every ideograph and GetGlyphRangesKorean is every Hangul syllable. Either one, from a
            // complete system face, makes an atlas a phone will not build. The menu's own characters are added from
            // its strings below; simplified common and the Japanese list are small enough to fit.
            if (whole) {
#if defined(__ANDROID__)
                if (lang == "ja") cb.AddRanges(io.Fonts->GetGlyphRangesJapanese());
                else if (lang != "ko") cb.AddRanges(io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
#else
                cb.AddRanges(lang == "ja" ? io.Fonts->GetGlyphRangesJapanese()
                             : lang == "ko" ? io.Fonts->GetGlyphRangesKorean()
                             : lang == "zh-TW" ? io.Fonts->GetGlyphRangesChineseFull()
                                               : io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
#endif
            }
            struct Visit {
                static void fn(const char* s, void* p) { static_cast<ImFontGlyphRangesBuilder*>(p)->AddText(s); }
            };
            ui_visit_texts(lang.c_str(), Visit::fn, &cb);
            // Kept even when the whole list is dropped for a tall atlas (a big window).
            if (lang == "ko")
                for (ImWchar c : kCommonHangul) cb.AddChar(c);
        }
        for (const UiLanguage& l : ui_languages()) cb.AddText(l.native_name);
        cb.AddText("简体中文繁體中文日本語한국어");  // the game's language list (settings.cpp)
        cb.BuildRanges(&cjk_ranges);
    };
    build_cjk_ranges(true);
    auto add = [&](float px, const Embedded& own) -> ImFont* {
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        ImFont* f = nullptr;
        if (own.data) {
            cfg.FontDataOwnedByAtlas = false;  // static data: the atlas only reads it
            f = io.Fonts->AddFontFromMemoryTTF(const_cast<void*>(own.data), own.size, px, &cfg, ranges.Data);
        } else if (!latin.empty()) {
            f = io.Fonts->AddFontFromFileTTF(latin.c_str(), px, &cfg, ranges.Data);
        }
        if (!f) {
            ImFontConfig d;
            d.SizePixels = px;
            f = io.Fonts->AddFontDefault(&d);
        }
        // Fredoka (the embedded title font) has no Cyrillic and little of Latin Extended: the embedded Nunito draws
        // those, so a Russian title or button does not depend on the system having one of the fonts above. Merged
        // glyphs only fill codepoints the font lacks, so the atlas grows by those alone.
        if (f && own.data && g_embedded_body.data && own.data != g_embedded_body.data) {
            ImFontConfig m;
            m.MergeMode = true;
            m.OversampleH = 2;
            m.FontDataOwnedByAtlas = false;
            io.Fonts->AddFontFromMemoryTTF(const_cast<void*>(g_embedded_body.data), g_embedded_body.size, px, &m,
                                           ranges.Data);
        }
        // Under an embedded font the system's covers what it still lacks.
        std::string under = own.data && !latin.empty() ? latin : cover;
        if (f && (own.data || !latin.empty()) && !under.empty()) {
            ImFontConfig m;
            m.MergeMode = true;
            m.OversampleH = 2;
            io.Fonts->AddFontFromFileTTF(under.c_str(), px, &m, ranges.Data);
        }
        auto merge_embedded = [&] {
            ImFontConfig m;
            m.MergeMode = true;
            m.OversampleH = 1;
            m.FontDataOwnedByAtlas = false;
            io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kUiCjkTtf), kUiCjkTtfSize, px, &m, cjk_ranges.Data);
            if (kUiHangulTtfSize > 0) {
                ImFontConfig h;
                h.MergeMode = true;
                h.OversampleH = 1;
                h.FontDataOwnedByAtlas = false;
                io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kUiHangulTtf), kUiHangulTtfSize, px, &h,
                                               cjk_ranges.Data);
            }
        };
        if (!extra.empty()) {
            ImFontConfig m;
            m.MergeMode = true;
            m.OversampleH = 1;
            m.FontNo = cjk_index;
            io.Fonts->AddFontFromFileTTF(extra.c_str(), px, &m, cjk_ranges.Data);
        }
        // A phone's CJK face is often simplified Chinese only (Noto Sans SC, MiSans, HarmonyOS Sans): it draws 中 but
        // lacks Hangul, kana and traditional characters. The embedded subset fills those holes. MergeMode keeps the
        // system glyph where both have one.
#if defined(_WIN32)
        // Names typed in the game (islands, players) can use any Hangul syllable, more than the embedded subset has.
        // Malgun Gothic ships with Windows and fills those holes; the faces merged above keep their own glyphs.
        std::error_code ko_ec;
        if (cjk && lang == "ko" && std::filesystem::exists("C:\\Windows\\Fonts\\malgunbd.ttf", ko_ec)) {
            ImFontConfig m;
            m.MergeMode = true;
            m.OversampleH = 1;
            io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\malgunbd.ttf", px, &m, cjk_ranges.Data);
        }
#endif
        merge_embedded();
        return f;
    };
    // The icons: their own font, so each is drawn at the size it needs.
    auto add_icons = [&]() -> ImFont* {
        if (!g_embedded_icons.data) return nullptr;
        static const ImWchar pua[] = {0xe000, 0xf8ff, 0};
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        cfg.OversampleH = 2;
        return io.Fonts->AddFontFromMemoryTTF(const_cast<void*>(g_embedded_icons.data), g_embedded_icons.size,
                                              std::round(56.0f * scale), &cfg, pua);
    };
    // The Horizons rows' size of the body face, and the wordmark's letters (one word costs the atlas little). ImGui
    // sizes a face by its line (Nunito's is 1.364 em, Fredoka's 1.21): 42 gives Nunito the capitals of the reference's
    // 27 px Seurat (0.793 em against Nunito's 0.705), and widths within 2 %; 77 is the reference's 64 px Fredoka.
    auto add_horizons = [&](ThemeFonts& f) {
        f.large = add(std::round(42.0f * scale), g_embedded_body);
        f.wordmark = nullptr;
        add_icon_rects(scale);
        if (!g_embedded_title.data) return;
        static const ImWchar letters[] = {'H', 'H', 'i', 'i', 'n', 'o', 'r', 's', 'z', 'z', 0};
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        cfg.OversampleH = 2;
        f.wordmark = io.Fonts->AddFontFromMemoryTTF(const_cast<void*>(g_embedded_title.data), g_embedded_title.size,
                                                    std::round(77.0f * scale), &cfg, letters);
    };
    ThemeFonts fonts;
    fonts.body = add(std::round(20.0f * scale), g_embedded_body);
    fonts.title = add(std::round(30.0f * scale), g_embedded_title);
    fonts.icons = add_icons();
    add_horizons(fonts);
    // A font file the atlas cannot use makes the whole build fail and leaves it empty (0x0), and a zero-sized texture
    // crashes the Android driver. Then: the built-in font alone.
    unsigned char* px = nullptr;
    int w = 0, h = 0;
    auto built = [&] { return io.Fonts->Build() && (io.Fonts->GetTexDataAsRGBA32(&px, &w, &h), w > 0 && h > 0); };
    if (!built() && !extra.empty()) {  // the system face parsed and still would not pack: the embedded subset
        THEME_LOG("ui: the fonts did not build with %s: the embedded CJK font", extra.c_str());
        io.Fonts->Clear();
        extra.clear();
        embed = true;
        fonts.body = add(std::round(20.0f * scale), g_embedded_body);
        fonts.title = add(std::round(30.0f * scale), g_embedded_title);
        fonts.icons = add_icons();
        add_horizons(fonts);
    } else if (embed) {
        THEME_LOG("ui: no system CJK font stb can draw: the embedded Noto subset (%d bytes)", kUiCjkTtfSize);
    }
    if (!built()) {
        THEME_LOG("ui: the fonts did not build (%s, %s, %s): the built-in font instead", latin.c_str(), cover.c_str(),
            extra.c_str());
        io.Fonts->Clear();
        ImFontConfig d;
        d.SizePixels = std::round(20.0f * scale);
        fonts.body = io.Fonts->AddFontDefault(&d);
        ImFontConfig t;
        t.SizePixels = std::round(30.0f * scale);
        fonts.icons = nullptr;
        fonts.title = io.Fonts->AddFontDefault(&t);
        fonts.large = fonts.body, fonts.wordmark = nullptr;
        add_icon_rects(scale);
        io.Fonts->Build();
    }
    // An atlas taller than a texture can be draws every glyph as a solid block: zh-TW's full list at Menu size 150 %
    // packed 4096x32768 against 16384, D3D11's limit (the SDL renderer's on Windows). Then the menu's own characters.
    if (cjk && io.Fonts->TexHeight > 16384) {
        THEME_LOG("ui: the %s font atlas is %dx%d: the menu's own characters only", lang.c_str(), io.Fonts->TexWidth,
                  io.Fonts->TexHeight);
        io.Fonts->Clear();
        build_cjk_ranges(false);
        fonts.body = add(std::round(20.0f * scale), g_embedded_body);
        fonts.title = add(std::round(30.0f * scale), g_embedded_title);
        fonts.icons = add_icons();
        add_horizons(fonts);
        io.Fonts->Build();
    }
    fill_icon_rects();
    g_icon_font = fonts.icons;
    return fonts;
}

namespace {
float g_style_scale = 1;  // theme_apply_style's: the buttons' frame heights are in it
}

void theme_apply_style(float scale) {
    g_style_scale = scale;
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    s.WindowRounding = 28.0f;
    s.ChildRounding = 22.0f;
    s.FrameRounding = 14.0f;
    s.PopupRounding = 16.0f;
    s.GrabRounding = 14.0f;
    s.TabRounding = 14.0f;
    s.ScrollbarRounding = 12.0f;
    s.WindowPadding = ImVec2(26, 22);
    s.FramePadding = ImVec2(14, 8);
    s.ItemSpacing = ImVec2(12, 12);
    s.ItemInnerSpacing = ImVec2(10, 8);
    s.ScrollbarSize = 14.0f;
    s.GrabMinSize = 22.0f;
    s.WindowBorderSize = 0;
    s.ChildBorderSize = 0;
    s.FrameBorderSize = 1.5f;  // dropdowns, sliders and fields: paper edged in deep sand, apart from the sand
    s.PopupBorderSize = 0;
    s.ScaleAllSizes(scale);
    s.FrameRounding *= 2;  // pills (clamped to half the height)
    s.PopupRounding *= 1.4f;
    s.WindowRounding *= 30.0f / 28.0f;
    // The Horizons look (docs/UI_DESIGN.md, Colour): the cream page, its ink, the focus bar's orange for what is
    // chosen, blue for focus and title bars, the button's teal for what is on.
    auto rgb = [](int r, int g, int b, float a = 1.0f) { return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a); };
    auto u = [](ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); };
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = u(kHzText);
    c[ImGuiCol_TextDisabled] = rgb(176, 158, 136);
    c[ImGuiCol_WindowBg] = u(kHzPage);
    c[ImGuiCol_ChildBg] = u(kHzStrip);
    c[ImGuiCol_PopupBg] = u(kHzPage);
    c[ImGuiCol_Border] = u(kHzDash);
    c[ImGuiCol_FrameBg] = u(kHzPage);  // fields on the strip's cream, edged in the dashes' orange
    c[ImGuiCol_FrameBgHovered] = rgb(255, 250, 230);
    c[ImGuiCol_FrameBgActive] = u(kHzBarA);
    c[ImGuiCol_TitleBg] = u(kHzHeader);
    c[ImGuiCol_TitleBgActive] = u(kHzHeader);
    c[ImGuiCol_ScrollbarBg] = rgb(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = rgb(226, 212, 174);
    c[ImGuiCol_ScrollbarGrabHovered] = rgb(208, 192, 150);
    c[ImGuiCol_ScrollbarGrabActive] = rgb(190, 172, 128);
    c[ImGuiCol_CheckMark] = u(kHzTeal);
    c[ImGuiCol_SliderGrab] = u(kHzTabSel);
    c[ImGuiCol_SliderGrabActive] = u(kHzTabSel);
    c[ImGuiCol_Button] = u(kHzPage);  // also a dropdown's arrow box: the same as its frame
    c[ImGuiCol_ButtonHovered] = rgb(255, 250, 230);
    c[ImGuiCol_ButtonActive] = u(kHzDash);
    c[ImGuiCol_Header] = u(kHzBarB);  // the chosen item of a list, as the focus bar
    c[ImGuiCol_HeaderHovered] = u(kHzBarA);
    c[ImGuiCol_HeaderActive] = u(kHzBarA);
    c[ImGuiCol_Separator] = u(kHzDash);
    c[ImGuiCol_Tab] = u(kHzStrip);
    c[ImGuiCol_TabHovered] = u(kHzBarB);
    c[ImGuiCol_TabSelected] = u(kHzHeader);
    c[ImGuiCol_PlotHistogram] = u(kHzTeal);
    c[ImGuiCol_NavCursor] = u(kHzTabSel);
    c[ImGuiCol_ModalWindowDimBg] = rgb(20, 40, 60, 110 / 255.0f);
}

ImU32 theme_shade(ImU32 c, float k) {
    auto ch = [&](int s) {
        float v = float((c >> s) & 0xFF);
        v = k < 1 ? v * k : v + (255 - v) * (k - 1);
        return int(std::clamp(v, 0.0f, 255.0f));
    };
    return IM_COL32(ch(IM_COL32_R_SHIFT), ch(IM_COL32_G_SHIFT), ch(IM_COL32_B_SHIFT), (c >> IM_COL32_A_SHIFT) & 0xFF);
}

ImU32 theme_mix(ImU32 a, ImU32 b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    ImVec4 x = ImGui::ColorConvertU32ToFloat4(a), y = ImGui::ColorConvertU32ToFloat4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t, x.z + (y.z - x.z) * t,
                                                 x.w + (y.w - x.w) * t));
}

void theme_emblem(ImDrawList* dl, ImVec2 c, float size) {
    const float tile = size * 14 / 16;
    if (!draw_baked(dl, kEmblemIcon, c, tile, IM_COL32_WHITE, 0))  // the atlas without it: the icon's blue tile
        dl->AddRectFilled(ImVec2(c.x - tile * 0.5f, c.y - tile * 0.5f), ImVec2(c.x + tile * 0.5f, c.y + tile * 0.5f),
                          IM_COL32(0, 143, 212, 255), tile * 0.19f);
}

float theme_hover(bool clickable) {
    bool hov = clickable && ImGui::IsItemHovered();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    float* v = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetItemID() ^ 0x5eedu, 0.0f);
    float target = hov ? 1.0f : 0.0f;
    *v += (target - *v) * std::min(1.0f, ImGui::GetIO().DeltaTime * 18.0f);
    if (std::fabs(target - *v) < 0.01f) *v = target;
    return *v;
}

bool theme_nav_focused() { return ImGui::IsItemFocused() && ImGui::GetCurrentContext()->NavCursorVisible; }

bool theme_button(const char* label, ImVec2 size, bool danger) {
    const float h = ImGui::GetFrameHeight() * 1.1f;
    const char* end = ImGui::FindRenderedTextEnd(label);
    const ImVec2 ts = ImGui::CalcTextSize(label, end);
    float w = size.x > 0 ? size.x : size.x < 0 ? ImGui::GetContentRegionAvail().x : ts.x + ImGui::GetStyle().FramePadding.x * 2;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));
    const bool pressed = ImGui::InvisibleButton(label, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    const bool enabled = !(ImGui::GetCurrentContext()->LastItemData.ItemFlags & ImGuiItemFlags_Disabled);
    if (enabled) theme_hover();  // the pointing hand
    const bool selected = enabled && (ImGui::IsItemHovered() || theme_nav_focused() || ImGui::IsItemActive());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 ink = hz_button_face(dl, p, ImVec2(p.x + w, p.y + h),
                                     !enabled ? kHzButtonDisabled : selected ? kHzButtonSelected : kHzButtonNormal,
                                     g_style_scale, danger);
    dl->AddText(ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), ink, label, end);
    return pressed && enabled;
}

void theme_icon(ImDrawList* dl, int icon, ImVec2 c, float r, ImU32 col) {
    // The solid picture: 110 of its 128 px across 1.42 r, as Lucide's 20 of 24 across its 1.7 r line.
    if (icon == kIconUp || icon == kIconDown) {
        if (draw_baked(dl, kIconArrow, c, r * 1.65f, col, icon == kIconDown ? 2 : 0)) return;
    } else if (draw_baked(dl, icon, c, r * 1.65f, col, 0)) {
        return;
    }
    // Lucide's glyph, about the line icons' 1.4 r wide.
    const bool drawn = icon == kIconPlay || icon == kIconUp || icon == kIconDown || icon == kIconTrash ||
                       icon == kIconSpeaker || icon == kIconSpeakerOff;  // not in its subset
    if (g_icon_font && !drawn) {
        const char* g = nullptr;
        switch (icon) {
            case kIconLeaf: g = ICON_LC_LEAF; break;
            case kIconScreen: g = ICON_LC_MONITOR; break;
            case kIconNote: g = ICON_LC_MUSIC; break;
            case kIconController: g = ICON_LC_GAMEPAD_2; break;
            case kIconHouse: g = ICON_LC_HOUSE; break;
            case kIconFolder: g = ICON_LC_FOLDER_OPEN; break;
            case kIconKey: g = ICON_LC_KEY; break;
            case kIconBox: g = ICON_LC_PACKAGE; break;
            case kIconPlus: g = ICON_LC_PLUS; break;
            case kIconCheck: g = ICON_LC_CHECK; break;
            case kIconCross: g = ICON_LC_X; break;
            case kIconGear: g = ICON_LC_SETTINGS; break;
            case kIconGlobe: g = ICON_LC_GLOBE; break;
            case kIconWarning: g = ICON_LC_TRIANGLE_ALERT; break;
            case kIconText: g = ICON_LC_FILE_TEXT; break;
            case kIconHammer: g = ICON_LC_HAMMER; break;
            case kIconMonitorDown: g = ICON_LC_MONITOR_DOWN; break;
            case kIconRefresh: g = ICON_LC_REFRESH_CW; break;
            case kIconHeart: g = ICON_LC_HEART; break;
            case kIconPuzzle: g = ICON_LC_PUZZLE; break;
            case kIconDownload: g = ICON_LC_DOWNLOAD; break;
            default: g = ICON_LC_INFO; break;
        }
        const float fs = r * 1.7f;
        const ImVec2 ts = g_icon_font->CalcTextSizeA(fs, FLT_MAX, 0, g);
        dl->AddText(g_icon_font, fs, ImVec2(std::round(c.x - ts.x * 0.5f), std::round(c.y - ts.y * 0.5f)), col, g);
        return;
    }
    float t = std::max(1.5f, r * 0.14f);
    auto P = [&](float x, float y) { return ImVec2(c.x + r * x, c.y + r * y); };
    switch (icon) {
        case kIconLeaf:
            dl->AddBezierQuadratic(P(-0.6f, 0.6f), P(-0.7f, -0.8f), P(0.6f, -0.6f), col, t);
            dl->AddBezierQuadratic(P(-0.6f, 0.6f), P(0.8f, 0.7f), P(0.6f, -0.6f), col, t);
            dl->AddLine(P(-0.6f, 0.6f), P(0.2f, -0.2f), col, t);
            break;
        case kIconScreen:
            dl->AddRect(P(-0.7f, -0.5f), P(0.7f, 0.35f), col, r * 0.12f, 0, t);
            dl->AddLine(P(-0.3f, 0.65f), P(0.3f, 0.65f), col, t);
            break;
        case kIconNote:
            dl->AddCircleFilled(P(-0.3f, 0.45f), r * 0.25f, col);
            dl->AddLine(P(-0.07f, 0.45f), P(-0.07f, -0.6f), col, t);
            dl->AddLine(P(-0.07f, -0.6f), P(0.5f, -0.35f), col, t);
            break;
        case kIconController:
            dl->AddRect(P(-0.75f, -0.35f), P(0.75f, 0.4f), col, r * 0.35f, 0, t);
            dl->AddLine(P(-0.45f, 0), P(-0.15f, 0), col, t);
            dl->AddLine(P(-0.3f, -0.15f), P(-0.3f, 0.15f), col, t);
            dl->AddCircleFilled(P(0.35f, 0), r * 0.1f, col);
            break;
        case kIconHouse:
            dl->AddTriangle(P(0, -0.7f), P(-0.75f, -0.05f), P(0.75f, -0.05f), col, t);
            dl->AddRect(P(-0.5f, -0.05f), P(0.5f, 0.6f), col, 0, 0, t);
            break;
        case kIconFolder:
            dl->AddRect(P(-0.75f, -0.4f), P(0.75f, 0.55f), col, r * 0.12f, 0, t);
            dl->AddLine(P(-0.75f, -0.4f), P(-0.7f, -0.6f), col, t);
            dl->AddLine(P(-0.7f, -0.6f), P(-0.15f, -0.6f), col, t);
            dl->AddLine(P(-0.15f, -0.6f), P(-0.05f, -0.4f), col, t);
            break;
        case kIconKey:
            dl->AddCircle(P(-0.35f, 0), r * 0.32f, col, 0, t);
            dl->AddLine(P(-0.03f, 0), P(0.75f, 0), col, t);
            dl->AddLine(P(0.55f, 0), P(0.55f, 0.3f), col, t);
            dl->AddLine(P(0.75f, 0), P(0.75f, 0.25f), col, t);
            break;
        case kIconBox:
            dl->AddRect(P(-0.65f, -0.3f), P(0.65f, 0.6f), col, r * 0.08f, 0, t);
            dl->AddLine(P(-0.75f, -0.3f), P(0.75f, -0.3f), col, t);
            dl->AddLine(P(0, -0.3f), P(0, 0.6f), col, t);
            dl->AddBezierQuadratic(P(0, -0.3f), P(-0.5f, -0.9f), P(-0.15f, -0.3f), col, t);
            dl->AddBezierQuadratic(P(0, -0.3f), P(0.5f, -0.9f), P(0.15f, -0.3f), col, t);
            break;
        case kIconPlus:
            dl->AddLine(P(-0.55f, 0), P(0.55f, 0), col, t * 1.3f);
            dl->AddLine(P(0, -0.55f), P(0, 0.55f), col, t * 1.3f);
            break;
        case kIconCheck:
            dl->AddLine(P(-0.5f, 0.02f), P(-0.12f, 0.4f), col, t * 1.4f);
            dl->AddLine(P(-0.12f, 0.4f), P(0.55f, -0.38f), col, t * 1.4f);
            break;
        case kIconCross:
            dl->AddLine(P(-0.4f, -0.4f), P(0.4f, 0.4f), col, t * 1.4f);
            dl->AddLine(P(-0.4f, 0.4f), P(0.4f, -0.4f), col, t * 1.4f);
            break;
        case kIconPlay:
            dl->AddTriangleFilled(P(-0.35f, -0.55f), P(-0.35f, 0.55f), P(0.6f, 0), col);
            break;
        case kIconGear:
            for (int k = 0; k < 8; k++) {
                float a = float(k) * 3.14159265f / 4;
                dl->AddLine(P(std::cos(a) * 0.45f, std::sin(a) * 0.45f), P(std::cos(a) * 0.72f, std::sin(a) * 0.72f),
                            col, t * 1.4f);
            }
            dl->AddCircle(c, r * 0.45f, col, 0, t);
            dl->AddCircle(c, r * 0.16f, col, 0, t);
            break;
        case kIconGlobe:
            dl->AddCircle(c, r * 0.7f, col, 0, t);
            dl->AddEllipse(c, ImVec2(r * 0.3f, r * 0.7f), col, 0, 0, t);
            dl->AddLine(P(-0.7f, 0), P(0.7f, 0), col, t);
            break;
        case kIconWarning:
            dl->AddTriangle(P(0, -0.7f), P(-0.75f, 0.6f), P(0.75f, 0.6f), col, t);
            dl->AddLine(P(0, -0.25f), P(0, 0.2f), col, t);
            dl->AddCircleFilled(P(0, 0.4f), t * 0.7f, col);
            break;
        case kIconText:
            dl->AddRect(P(-0.6f, -0.7f), P(0.6f, 0.7f), col, r * 0.1f, 0, t);
            for (float y : {-0.35f, 0.0f, 0.35f}) dl->AddLine(P(-0.35f, y), P(0.35f, y), col, t);
            break;
        case kIconUp:
        case kIconDown: {
            const float y = icon == kIconUp ? -0.6f : 0.6f;
            dl->AddLine(P(0, -y), P(0, y), col, t * 1.3f);
            dl->AddLine(P(-0.45f, y * 0.25f), P(0, y), col, t * 1.3f);
            dl->AddLine(P(0.45f, y * 0.25f), P(0, y), col, t * 1.3f);
            break;
        }
        case kIconTrash:
            dl->AddLine(P(-0.6f, -0.4f), P(0.6f, -0.4f), col, t);
            dl->AddRect(P(-0.22f, -0.7f), P(0.22f, -0.4f), col, 0, 0, t);
            dl->AddLine(P(-0.45f, -0.4f), P(-0.38f, 0.7f), col, t);
            dl->AddLine(P(0.45f, -0.4f), P(0.38f, 0.7f), col, t);
            dl->AddLine(P(-0.38f, 0.7f), P(0.38f, 0.7f), col, t);
            for (float x : {-0.15f, 0.15f}) dl->AddLine(P(x, -0.1f), P(x, 0.42f), col, t);
            break;
        case kIconSpeaker:
        case kIconSpeakerOff:
            dl->AddRectFilled(P(-0.7f, -0.25f), P(-0.38f, 0.25f), col);
            dl->AddQuadFilled(P(-0.4f, -0.25f), P(0.05f, -0.65f), P(0.05f, 0.65f), P(-0.4f, 0.25f), col);
            if (icon == kIconSpeakerOff) {
                dl->AddLine(P(0.3f, -0.3f), P(0.75f, 0.3f), col, t);
                dl->AddLine(P(0.3f, 0.3f), P(0.75f, -0.3f), col, t);
            } else {
                dl->PathArcTo(P(0.05f, 0), r * 0.35f, -0.9f, 0.9f);
                dl->PathStroke(col, 0, t);
                dl->PathArcTo(P(0.05f, 0), r * 0.65f, -0.9f, 0.9f);
                dl->PathStroke(col, 0, t);
            }
            break;
        default:  // info
            dl->AddCircle(c, r * 0.7f, col, 0, t);
            dl->AddLine(P(0, -0.05f), P(0, 0.4f), col, t);
            dl->AddCircleFilled(P(0, -0.32f), t * 0.8f, col);
            break;
    }
}

// ---- The Horizons look ----------------------------------------------------------------------------------------------
// Sizes in design pixels come from the approved reference, drawn at 1920x1080: its pixels times 2/3.

namespace {

using Poly = std::vector<ImVec2>;

// A rounded rectangle's outline, clockwise from the top left corner's start: corners of radius r, `exp` 2 a circle,
// 3 the squarer curve of the focus bar.
Poly rounded_rect(ImVec2 a, ImVec2 b, float r, float exp = 2, int steps = 10) {
    Poly out;
    const ImVec2 c[4] = {{a.x + r, a.y + r}, {b.x - r, a.y + r}, {b.x - r, b.y - r}, {a.x + r, b.y - r}};
    for (int k = 0; k < 4; k++) {
        for (int i = 0; i <= steps; i++) {
            const float t = IM_PI * (1.0f + 0.5f * float(k)) + IM_PI * 0.5f * float(i) / float(steps);
            const float cs = std::cos(t), sn = std::sin(t);
            const float x = std::copysign(std::pow(std::fabs(cs), 2.0f / exp), cs);
            const float y = std::copysign(std::pow(std::fabs(sn), 2.0f / exp), sn);
            out.push_back(ImVec2(c[k].x + r * x, c[k].y + r * y));
        }
    }
    return out;
}

// The part of convex polygon `poly` inside convex polygon `clip` (both clockwise on screen: y down).
Poly clip_convex(const Poly& poly, const Poly& clip) {
    Poly out = poly;
    for (size_t i = 0; i < clip.size() && !out.empty(); i++) {
        const ImVec2 a = clip[i], b = clip[(i + 1) % clip.size()];
        auto inside = [&](ImVec2 p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) >= 0; };
        auto cut = [&](ImVec2 p, ImVec2 q) {
            const float dp = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
            const float dq = (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x);
            const float t = dp / (dp - dq);
            return ImVec2(p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t);
        };
        Poly in = std::move(out);
        out.clear();
        for (size_t k = 0; k < in.size(); k++) {
            const ImVec2 p = in[k], q = in[(k + 1) % in.size()];
            if (inside(p)) {
                out.push_back(p);
                if (!inside(q)) out.push_back(cut(p, q));
            } else if (inside(q)) {
                out.push_back(cut(p, q));
            }
        }
    }
    return out;
}

// The rim's colours where its edge faces right, down, left and up; the header's and the page's.
constexpr ImU32 kRimHeader[4] = {IM_COL32(17, 137, 197, 255), IM_COL32(17, 137, 197, 255),
                                 IM_COL32(71, 194, 248, 255), IM_COL32(62, 183, 239, 255)};
constexpr ImU32 kRimPage[4] = {IM_COL32(196, 201, 179, 255), IM_COL32(212, 216, 201, 255),
                               IM_COL32(245, 246, 242, 255), IM_COL32(245, 246, 242, 255)};

// A rim colour for an edge facing `phi` (0 right, pi/2 down): the four sides' colours, cos^2 weights between them.
ImU32 rim_color(float phi, bool header) {
    const ImU32* side = header ? kRimHeader : kRimPage;
    float r = 0, g = 0, b = 0, total = 0;
    for (int k = 0; k < 4; k++) {
        const float w = std::pow(std::max(0.0f, std::cos(phi - IM_PI * 0.5f * float(k))), 2.0f);
        const ImVec4 c = ImGui::ColorConvertU32ToFloat4(side[k]);
        r += c.x * w, g += c.y * w, b += c.z * w, total += w;
    }
    return ImGui::ColorConvertFloat4ToU32(ImVec4(r / total, g / total, b / total, 1));
}

// The header's wave: 3.3 px each way, one period per 853 px.
float wave(float x, float scale) { return 3.33f * scale * std::sin(2 * IM_PI * x / (853.3f * scale)); }

void capsule(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col) { dl->AddRectFilled(a, b, col, (b.y - a.y) * 0.5f); }

}  // namespace

HzRect hz_card(ImDrawList* dl, ImVec2 a, ImVec2 b, float header_h, float scale, bool framed) {
    const float rim = framed ? 8.0f * scale : 0, r_out = framed ? 31.3f * scale : 0, r_in = framed ? r_out - rim : 0;
    const HzRect in{ImVec2(a.x + rim, a.y + rim), ImVec2(b.x - rim, b.y - rim)};
    const float edge = in.min.y + header_h;
    // The page and the header reach halfway under the rim, so its edge lies over them and never shows a seam.
    const float under = rim * 0.5f, r_under = r_in + under;
    const ImVec2 ua(in.min.x - under, in.min.y - under), ub(in.max.x + under, in.max.y + under);
    dl->AddRectFilled(ua, ub, kHzPage, r_under);
    // The header: one shape, rounded at the top, its bottom edge the wave.
    dl->PathArcTo(ImVec2(ua.x + r_under, ua.y + r_under), r_under, IM_PI, IM_PI * 1.5f);
    dl->PathArcTo(ImVec2(ub.x - r_under, ua.y + r_under), r_under, IM_PI * 1.5f, IM_PI * 2);
    for (float x = ub.x;; x -= 6.0f * scale) {
        x = std::max(x, ua.x);
        dl->PathLineTo(ImVec2(x, edge + wave(x - a.x, scale)));
        if (x <= ua.x) break;
    }
    dl->PathFillConcave(kHzHeader);
    // Its pale capsules: the reference's, at the same fraction of the card's width, their sizes in design pixels. They
    // drift right, the pattern repeating every half width (the reference's right half as it is, again on the left).
    static const float kCaps[][3] = {{0.4704f, 120.0f, 22.7f}, {0.5860f, 93.3f, 110.7f}, {0.6640f, 100.0f, 53.3f},
                                     {0.8065f, 104.7f, 21.3f}, {0.8978f, 100.0f, 130.7f}, {0.5000f, 66.7f, 137.3f}};
    const float w = in.max.x - in.min.x, h = 40.7f * scale, period = w * 0.5f;
    const float drift = std::fmod(float(ImGui::GetTime()) * kHzCloudSpeed * scale, period);
    dl->PushClipRect(in.min, ImVec2(in.max.x, edge), true);
    for (const auto& c : kCaps) {
        const float cy = in.min.y + c[2] * scale;
        if (cy + h * 0.5f > edge - 4.0f * scale) continue;  // a short card: only the ones that fit in its header
        const float x0 = std::fmod(c[0] * w + drift, period) + in.min.x;
        for (float x = x0 - period; x < in.max.x; x += period)
            capsule(dl, ImVec2(x, cy - h * 0.5f), ImVec2(x + c[1] * scale, cy + h * 0.5f), kHzCapsule);
    }
    dl->PopClipRect();
    if (!framed) return in;
    // The rim: a ring whose colour follows the direction it faces, its two edges antialiased as ImGui does (the solid
    // part half a pixel in, a fringe fading over one pixel).
    const Poly outer = rounded_rect(a, b, r_out, 2, 12), inner = rounded_rect(in.min, in.max, r_in, 2, 12);
    // The side segments split where the header's wave meets each side: the colour changes there.
    const ImVec2 mid((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    const float split_l = edge + wave(in.min.x - a.x, scale), split_r = edge + wave(in.max.x - a.x, scale);
    auto split = [&](ImVec2 p) { return p.x < mid.x ? split_l : split_r; };
    Poly o2, i2;
    for (size_t k = 0; k < outer.size(); k++) {
        o2.push_back(outer[k]), i2.push_back(inner[k]);
        const ImVec2 p = outer[k], q = outer[(k + 1) % outer.size()];
        const float e = split(p);
        if ((p.y - e) * (q.y - e) < 0) {
            for (float d : {-0.01f, 0.01f}) {
                const float y = e + d * (q.y > p.y ? 1 : -1);
                o2.push_back(ImVec2(p.x, y)), i2.push_back(ImVec2(inner[k].x, y));
            }
        }
    }
    auto color_at = [&](ImVec2 p) {
        const float nx = p.x - std::clamp(p.x, a.x + r_out, b.x - r_out);
        const float ny = p.y - std::clamp(p.y, a.y + r_out, b.y - r_out);
        const float phi = (nx == 0 && ny == 0) ? std::atan2(p.y - mid.y, 0.0f) : std::atan2(ny, nx);
        return rim_color(phi, p.y < split(p));
    };
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const int n = int(o2.size());
    struct Ring {
        ImVec2 p[4];  // outward: the outer fringe, the outer solid edge, the inner solid edge, the inner fringe
        ImU32 col;
    };
    std::vector<Ring> ring(static_cast<size_t>(n));
    for (int k = 0; k < n; k++) {
        const ImVec2 d(o2[k].x - i2[k].x, o2[k].y - i2[k].y);  // corresponding points: the ring's own direction
        const float len = std::max(1e-3f, std::sqrt(d.x * d.x + d.y * d.y)), nx = d.x / len * 0.5f, ny = d.y / len * 0.5f;
        ring[size_t(k)] = {{ImVec2(o2[k].x + nx, o2[k].y + ny), ImVec2(o2[k].x - nx, o2[k].y - ny),
                            ImVec2(i2[k].x + nx, i2[k].y + ny), ImVec2(i2[k].x - nx, i2[k].y - ny)},
                           color_at(o2[k])};
    }
    dl->PrimReserve(n * 18, n * 12);
    for (int k = 0; k < n; k++) {
        const Ring &rk = ring[size_t(k)], &rj = ring[size_t((k + 1) % n)];
        for (int band = 0; band < 3; band++) {  // fringe, solid, fringe
            const ImDrawIdx base = ImDrawIdx(dl->_VtxCurrentIdx);
            auto col = [&](const Ring& r, int i) { return (i == 0 || i == 3) ? (r.col & ~IM_COL32_A_MASK) : r.col; };
            dl->PrimWriteVtx(rk.p[band], uv, col(rk, band)), dl->PrimWriteVtx(rj.p[band], uv, col(rj, band));
            dl->PrimWriteVtx(rj.p[band + 1], uv, col(rj, band + 1)), dl->PrimWriteVtx(rk.p[band + 1], uv, col(rk, band + 1));
            dl->PrimWriteIdx(base), dl->PrimWriteIdx(ImDrawIdx(base + 1)), dl->PrimWriteIdx(ImDrawIdx(base + 2));
            dl->PrimWriteIdx(base), dl->PrimWriteIdx(ImDrawIdx(base + 2)), dl->PrimWriteIdx(ImDrawIdx(base + 3));
        }
    }
    return in;
}

namespace {

constexpr float kTabPitch = 65.33f, kTabRadius = 41.33f, kTabBand = 28.67f;  // the strip, per tab
constexpr float kShoulderGap = 48.7f, kShoulderDown = 23.3f, kShoulderH = 29.3f;  // L / R beside the end tabs

float shoulder_w(const char* label, float scale) {
    return std::max(kShoulderH * scale, ImGui::CalcTextSize(label).x * 0.9f + 14.0f * scale);
}

// An L / R label: a brown key cap with a cream rim and its letters in cream. Returns whether it was clicked.
bool shoulder(const char* id, ImVec2 c, const char* label, float scale) {
    const float w = shoulder_w(label, scale), h = kShoulderH * scale;
    const ImVec2 a(c.x - w * 0.5f, c.y - h * 0.5f), b(c.x + w * 0.5f, c.y + h * 0.5f);
    ImGui::SetCursorScreenPos(a);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    const float t = theme_hover();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rim = 2.7f * scale, round = 7.0f * scale;
    dl->AddRectFilled(ImVec2(a.x - rim, a.y - rim), ImVec2(b.x + rim, b.y + rim), kHzStrip, round + rim);
    dl->AddRectFilled(a, b, theme_mix(kHzShoulder, kHzTabSel, t * 0.5f), round);
    ImFont* f = ImGui::GetFont();
    const float fs = ImGui::GetFontSize() * 0.9f;
    const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, label);
    dl->AddText(f, fs, ImVec2(std::round(c.x - ts.x * 0.5f), std::round(c.y - ts.y * 0.5f)), kHzStrip, label);
    return clicked;
}

}  // namespace

float hz_tabs_width(int count, const char* l, const char* r, float scale) {
    const float rim = 2.7f * scale;
    if (!l || !r) return kTabRadius * scale * 2 + kTabPitch * scale * float(count - 1);
    return rim + shoulder_w(l, scale) * 0.5f + kShoulderGap * scale * 2 + kTabPitch * scale * float(count - 1) +
           shoulder_w(r, scale) * 0.5f + rim;
}

int hz_tabs(ImVec2 left, int count, int selected, const int* icons, const char* name, const char* l, const char* r,
            float scale, const ThemeFonts& fonts) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rim = 2.7f * scale, pitch = kTabPitch * scale, rad = kTabRadius * scale, cy = left.y;
    const bool shoulders = l && r;  // without: the launcher's setup steps, shown, not clicked
    const float first = shoulders ? left.x + rim + shoulder_w(l, scale) * 0.5f + kShoulderGap * scale : left.x + rad;
    const float last = first + pitch * float(count - 1);
    // The strip: one bump per tab over a band between the first and the last.
    dl->AddRectFilled(ImVec2(first, cy - kTabBand * scale), ImVec2(last, cy + kTabBand * scale), kHzStrip);
    for (int k = 0; k < count; k++) dl->AddCircleFilled(ImVec2(first + pitch * float(k), cy), rad, kHzStrip, 48);
    int picked = -1;
    for (int k = 0; k < count; k++) {
        const ImVec2 c(first + pitch * float(k), cy);
        float t = 0;
        if (shoulders) {
            ImGui::SetCursorScreenPos(ImVec2(c.x - pitch * 0.5f, cy - rad));
            ImGui::PushID(k);
            if (ImGui::InvisibleButton("##tab", ImVec2(pitch, rad * 2))) picked = k;
            t = theme_hover(k != selected);
            ImGui::PopID();
        }
        if (k == selected) hz_icon(dl, icons[k], c, 64.0f * scale, kHzTabSel);
        else hz_icon(dl, icons[k], c, 42.67f * scale, theme_mix(kHzTabOff, kHzTabSel, 0.45f * t));
    }
    if (selected >= 0 && selected < count && name && *name) {  // the open page's name in a blue pill above its tab
        ImFont* f = fonts.large ? fonts.large : ImGui::GetFont();
        const float fs = f->FontSize * ImGui::GetIO().FontGlobalScale * 0.706f;  // the reference's 28.8 px against the rows' 40.8
        const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, name);
        const float h = 29.7f * scale, w = ts.x + 40.0f * scale;
        // Without L / R nothing keeps a long name off the card's edge: it stays right of the strip's left end.
        const float x = shoulders ? first + pitch * float(selected) : std::max(first + pitch * float(selected), left.x + w * 0.5f);
        const float y = cy - 46.67f * scale;
        dl->AddRectFilled(ImVec2(x - w * 0.5f, y - h * 0.5f), ImVec2(x + w * 0.5f, y + h * 0.5f), kHzTabSel, h * 0.5f);
        dl->AddText(f, fs, ImVec2(std::round(x - ts.x * 0.5f), std::round(y - ts.y * 0.5f)), kHzTabText, name);
    }
    if (!shoulders) return -1;
    if (shoulder("##l", ImVec2(first - kShoulderGap * scale, cy + kShoulderDown * scale), l, scale))
        picked = (selected - 1 + count) % count;
    if (shoulder("##r", ImVec2(last + kShoulderGap * scale, cy + kShoulderDown * scale), r, scale))
        picked = (selected + 1) % count;
    return picked;
}

bool hz_nav_driving() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    return g.NavCursorVisible && g.NavHighlightItemUnderNav;
}

int hz_value_step(bool pad) {
    auto held = [&](ImGuiKey key, ImGuiKey dpad, ImGuiKey stick) {
        return ImGui::IsKeyPressed(key, true) || (pad && (ImGui::IsKeyPressed(dpad, true) || ImGui::IsKeyPressed(stick, true)));
    };
    return int(held(ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight)) -
           int(held(ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft));
}

namespace {
// The button's teal face (hz_button_face's normal state) for what is on or filled.
constexpr ImU32 kHzOnTeal = IM_COL32(13, 198, 184, 255);
constexpr float kSwitchW = 60.0f, kSwitchH = 32.0f, kKnobInset = 3.0f;  // design px
}  // namespace

float hz_switch_width(float scale) { return kSwitchW * scale; }

void hz_switch(ImDrawList* dl, ImVec2 a, ImVec2 b, bool on, float scale) {
    float* t = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetItemID() ^ 0x5717c4u, on ? 1.0f : 0.0f);
    *t += ((on ? 1.0f : 0.0f) - *t) * std::min(1.0f, ImGui::GetIO().DeltaTime * 18.0f);  // theme_hover's easing
    if (std::fabs(*t - (on ? 1.0f : 0.0f)) < 0.01f) *t = on ? 1.0f : 0.0f;
    const float w = kSwitchW * scale, h = kSwitchH * scale, r = h * 0.5f, knob = r - kKnobInset * scale;
    const ImVec2 p(b.x - w, std::round((a.y + b.y - h) * 0.5f));
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), theme_mix(kHzDim, kHzOnTeal, *t), r);
    const float cx = p.x + r + (w - 2 * r) * *t;
    dl->AddCircleFilled(ImVec2(cx, p.y + r), knob, kHzStrip, 32);
}

bool hz_slider(const char* id, int& v, int lo, int hi, const std::function<std::string(int)>& text, float width, bool pad,
               float scale) {
    const float h = ImGui::GetFrameHeight();
    const float text_w = std::max(ImGui::CalcTextSize(text(lo).c_str()).x, ImGui::CalcTextSize(text(hi).c_str()).x);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));
    ImGui::InvisibleButton(id, ImVec2(width, h), ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    // The track: from the left to the value's room, the knob's radius in from each end so it stays on it.
    const float knob = 13.0f * scale, track_h = 10.0f * scale, cy = p.y + h * 0.5f;
    const float x0 = p.x + knob, x1 = p.x + width - text_w - 16.0f * scale - knob;
    const int before = v;
    if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && x1 > x0) {
        const float f = std::clamp((ImGui::GetIO().MousePos.x - x0) / (x1 - x0), 0.0f, 1.0f);
        v = lo + int(std::lround(f * float(hi - lo)));
    }
    v = std::clamp(v + (ImGui::IsItemFocused() ? hz_value_step(pad) : 0), lo, hi);
    if (v != before) ImGui::MarkItemEdited(ImGui::GetItemID());  // IsItemDeactivatedAfterEdit after a drag
    const float f = hi > lo ? float(v - lo) / float(hi - lo) : 0.0f, kx = x0 + (x1 - x0) * f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(x0 - track_h * 0.5f, cy - track_h * 0.5f), ImVec2(x1 + track_h * 0.5f, cy + track_h * 0.5f),
                      kHzDim, track_h * 0.5f);
    dl->AddRectFilled(ImVec2(x0 - track_h * 0.5f, cy - track_h * 0.5f), ImVec2(kx, cy + track_h * 0.5f), kHzOnTeal,
                      track_h * 0.5f);
    dl->AddCircleFilled(ImVec2(kx, cy), knob, kHzOnTeal, 32);
    dl->AddCircleFilled(ImVec2(kx, cy), knob - kKnobInset * scale, kHzStrip, 32);
    const std::string shown = text(v);
    const ImVec2 ts = ImGui::CalcTextSize(shown.c_str());
    dl->AddText(ImVec2(p.x + width - ts.x, cy - ts.y * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), shown.c_str());
    return v != before;
}

bool hz_slider(const char* id, int& v, int lo, int hi, const char* fmt, float width, bool pad, float scale) {
    return hz_slider(id, v, lo, hi, [fmt](int i) {
        char b[64];
        return std::snprintf(b, sizeof b, fmt, i) > 0 ? std::string(b) : std::string();
    }, width, pad, scale);
}

void hz_subheading(const char* text, float scale) {
    ImGui::Dummy(ImVec2(0, 6.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_Text, kHzTabSel);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

bool hz_fold_heading(const char* id, const char* title, bool* open, ImFont* f, float fs, float pad, float scale) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos(), ts = f->CalcTextSizeA(fs, FLT_MAX, 0, title);
    const float w = std::max(ImGui::GetContentRegionAvail().x, ts.x + fs);  // a window sized to its content: the title
    ImGui::PushID(id);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));
    const bool clicked = ImGui::InvisibleButton("##fold", ImVec2(w, ts.y + 8 * scale), ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    ImGui::PopID();
    if (clicked) *open = !*open;
    if (hz_nav_driving() ? ImGui::IsItemFocused() : ImGui::IsItemHovered())
        hz_focus_bar(dl, ImVec2(p.x - pad, p.y - 4 * scale), ImVec2(p.x + w + pad, p.y + ts.y + 2 * scale), scale);
    // As tall as the capitals and centred on them (Nunito: 0.517 and 0.483 of the line), then a space.
    const float t = fs * 0.517f, cy = p.y + fs * 0.483f, x = p.x;
    if (*open)
        dl->AddTriangleFilled(ImVec2(x, cy - t * 0.433f), ImVec2(x + t, cy - t * 0.433f), ImVec2(x + t * 0.5f, cy + t * 0.433f),
                              kHzTabSel);
    else
        dl->AddTriangleFilled(ImVec2(x, cy - t * 0.5f), ImVec2(x + t * 0.866f, cy), ImVec2(x, cy + t * 0.5f), kHzTabSel);
    dl->AddText(f, fs, ImVec2(x + t + f->CalcTextSizeA(fs, FLT_MAX, 0, " ").x, p.y), kHzTabSel, title);
    hz_dashes(dl, ImVec2(p.x - pad * 0.5f, p.y + ts.y + 4 * scale), w + pad, scale);
    return clicked;
}

void hz_focus_bar(ImDrawList* dl, ImVec2 a, ImVec2 b, float scale) {
    const float h = b.y - a.y, r = std::min(21.3f * scale, h * 0.5f);
    const Poly shape = rounded_rect(a, b, r, 3, 10);
    dl->AddConvexPolyFilled(shape.data(), int(shape.size()), kHzBarA);
    // Stripes half a period wide rising to the right, fixed to the screen as the reference's pattern is.
    const float period = 42.67f * scale;
    for (float x = std::floor((a.x - h) / period) * period; x < b.x; x += period) {
        const Poly stripe = {ImVec2(x + h, a.y), ImVec2(x + h + period * 0.5f, a.y), ImVec2(x + period * 0.5f, b.y),
                             ImVec2(x, b.y)};
        const Poly in = clip_convex(stripe, shape);
        if (in.size() >= 3) dl->AddConvexPolyFilled(in.data(), int(in.size()), kHzBarB);
    }
}

namespace {

// The game's button outline (WorkBenchCraftBtnCorner, measured from a render of LCmnDialogBtn): straight top and bottom
// between superellipse corners 0.92 x the height wide and half of it tall, exponent 2.4.
Poly button_shape(ImVec2 a, ImVec2 b) {
    const float h = b.y - a.y, ry = h * 0.5f, rx = std::min(0.92f * h, (b.x - a.x) * 0.5f), e = 2.4f;
    Poly p;
    const ImVec2 c[4] = {ImVec2(b.x - rx, b.y - ry), ImVec2(a.x + rx, b.y - ry), ImVec2(a.x + rx, a.y + ry),
                         ImVec2(b.x - rx, a.y + ry)};
    // The corners half the height tall meet at the left and right ends: those points once only (a repeat, off by
    // rounding, gives clip_convex and ImGui's antialiasing an edge pointing anywhere).
    for (int q = 0; q < 4; q++)
        for (int k = 0; k < (q % 2 ? 12 : 13); k++) {
            const float t = (float(q) + float(k) / 12.0f) * IM_PI * 0.5f, ct = std::cos(t), st = std::sin(t);
            p.push_back(ImVec2(c[q].x + rx * std::copysign(std::pow(std::fabs(ct), 2 / e), ct),
                               c[q].y + ry * std::copysign(std::pow(std::fabs(st), 2 / e), st)));
        }
    return p;
}

float srgb(float linear) {
    return linear <= 0.0031308f ? linear * 12.92f : 1.055f * std::pow(linear, 1 / 2.4f) - 0.055f;
}

// A colour between two of the layout's (linear, 0-255) at t, blended as the game blends: in linear light.
ImU32 linear_mix(const float a[3], const float b[3], float t) {
    float c[3];
    for (int i = 0; i < 3; i++) c[i] = srgb((a[i] + (b[i] - a[i]) * t) / 255.0f);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], 1));
}

}  // namespace

ImU32 hz_button_face(ImDrawList* dl, ImVec2 a, ImVec2 b, HzButtonState state, float scale, bool danger) {
    // LCmnDialogBtn's materials (linear): the face (1,144,122), selected its base (19,193,171) and the loop's stripes
    // between (1,144,122) and (0,119,101), each pulsing over 1 s to (0,134,117) and (0,98,85) and back; disabled
    // (155,144,127) with text (70,68,62); the text (187,255,233). Danger: the same, its hue turned halfway round.
    static const float face[3] = {1, 144, 122}, rim[3] = {19, 193, 171}, hi[2][3] = {{1, 144, 122}, {0, 134, 117}},
                       lo[2][3] = {{0, 119, 101}, {0, 98, 85}};
    // Danger: the same colours with the hue turned halfway round (teal's opposite red), saturation and value kept.
    auto tone = [&](ImU32 c) {
        if (!danger) return c;
        const ImVec4 v = ImGui::ColorConvertU32ToFloat4(c);
        float h, s, val, r, g, b;
        ImGui::ColorConvertRGBtoHSV(v.x, v.y, v.z, h, s, val);
        ImGui::ColorConvertHSVtoRGB(std::fmod(h + 0.5f, 1.0f), s, val, r, g, b);
        return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, v.w));
    };
    const float w = b.x - a.x, h = b.y - a.y;
    if (state == kHzButtonDisabled) {
        const ImVec2 m(w * 0.025f, h * 0.025f);
        const Poly p = button_shape(ImVec2(a.x + m.x, a.y + m.y), ImVec2(b.x - m.x, b.y - m.y));
        dl->AddConvexPolyFilled(p.data(), int(p.size()), IM_COL32(204, 198, 187, 255));
        return IM_COL32(143, 141, 136, 255);
    }
    if (state == kHzButtonNormal) {  // at 95 %: selecting it grows it to the whole rect (the Select animation)
        const ImVec2 m(w * 0.025f, h * 0.025f);
        const Poly p = button_shape(ImVec2(a.x + m.x, a.y + m.y), ImVec2(b.x - m.x, b.y - m.y));
        dl->AddConvexPolyFilled(p.data(), int(p.size()), tone(linear_mix(face, face, 0)));
        return tone(IM_COL32(222, 255, 245, 255));
    }
    // Selected: the base, light, as a rim around the loop window, inset 10 of 292 and 9 of 138 at 1920 (6.5 % of the
    // height each side).
    const Poly outer = button_shape(a, b);
    dl->AddConvexPolyFilled(outer.data(), int(outer.size()), tone(linear_mix(rim, rim, 0)));
    const float in = h * 0.065f;
    const ImVec2 ia(a.x + in, a.y + in), ib(b.x - in, b.y - in);
    const Poly inner = button_shape(ia, ib);
    const float now = float(ImGui::GetTime()), pulse = std::fabs(std::fmod(now, 1.0f) * 2 - 1);  // 1 -> 0 -> 1 a second
    dl->AddConvexPolyFilled(inner.data(), int(inner.size()), tone(linear_mix(hi[1], hi[0], pulse)));
    // DeviceAppPattern04: stripes 64 px apart at 1920, one to one on the screen, rising to the right; its texture moves
    // by (-2, -6) tiles in 240 frames: 8 periods in 4 s, so they drift right at 2 periods a second.
    const float period = 42.67f * scale, shift = std::fmod(now * 2.0f, 1.0f) * period, sh = ib.y - ia.y;
    const ImU32 stripe = tone(linear_mix(lo[1], lo[0], pulse));
    for (float x = std::floor((ia.x - sh) / period) * period + shift - period; x < ib.x; x += period) {
        const Poly band = {ImVec2(x + sh, ia.y), ImVec2(x + sh + period * 0.5f, ia.y), ImVec2(x + period * 0.5f, ib.y),
                           ImVec2(x, ib.y)};
        const Poly cut = clip_convex(band, inner);
        if (cut.size() >= 3) dl->AddConvexPolyFilled(cut.data(), int(cut.size()), stripe);
    }
    return tone(IM_COL32(222, 255, 245, 255));
}

void hz_dashes(ImDrawList* dl, ImVec2 p, float w, float scale) {
    const float dash = 8.67f * scale, period = 17.0f * scale, th = 2.0f * scale;
    const int n = int((w + period - dash) / period);
    float x = p.x + (w - (float(n) * period - (period - dash))) * 0.5f;
    for (int k = 0; k < n; k++, x += period)
        dl->AddRectFilled(ImVec2(x, p.y - th * 0.5f), ImVec2(x + dash, p.y + th * 0.5f), kHzDash, th * 0.5f);
}

std::string hz_fit_value(std::string text, float room, const ThemeFonts& fonts) {
    ImFont* f = fonts.large ? fonts.large : ImGui::GetFont();
    const float fs = f->FontSize * ImGui::GetIO().FontGlobalScale * 0.94f;  // hz_value's
    if (room <= 0 || f->CalcTextSizeA(fs, FLT_MAX, 0, text.c_str()).x <= room) return text;
    while (!text.empty() && f->CalcTextSizeA(fs, FLT_MAX, 0, (text + "…").c_str()).x > room) {
        text.pop_back();
        while (!text.empty() && (uint8_t(text.back()) & 0xC0) == 0x80) text.pop_back();
        if (!text.empty() && uint8_t(text.back()) >= 0xC0) text.pop_back();
    }
    return text + "…";
}

int hz_value(ImVec2 p, float width, float h, const char* text, ImU32 col, bool arrows, float scale, const ThemeFonts& fonts,
             float* used) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* f = fonts.large ? fonts.large : ImGui::GetFont();
    const float fs = f->FontSize * ImGui::GetIO().FontGlobalScale * 0.94f, chev = 22.0f * scale;
    const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, text);
    const float right = p.x + width - (arrows ? chev : 0), cy = p.y + h * 0.5f;
    const float x = std::max(p.x + (arrows ? chev : 0), right - ts.x);
    dl->AddText(f, fs, ImVec2(std::round(x), std::round(cy - ts.y * 0.5f)), col, text);
    if (used) *used = p.x + width - x + chev;  // the name beside it does not move as the chevrons come and go
    if (!arrows) return 0;
    const float u = 6.5f * scale, th = 2.2f * scale;
    auto chevron = [&](float cx, int dir) {
        const ImVec2 pts[3] = {ImVec2(cx - u * 0.5f * float(dir), cy - u), ImVec2(cx + u * 0.5f * float(dir), cy),
                               ImVec2(cx - u * 0.5f * float(dir), cy + u)};
        dl->AddPolyline(pts, 3, kHzText, 0, th);
    };
    chevron(x - chev * 0.55f, -1);
    chevron(p.x + width - chev * 0.45f, 1);
    const ImVec2 m = ImGui::GetMousePos();
    if (m.y < p.y || m.y > p.y + h) return 0;
    if (m.x >= x - chev && m.x < x) return -1;
    if (m.x >= p.x + width - chev && m.x <= p.x + width) return 1;
    return 0;
}

int hz_choice_list(const char* id, ImVec2 anchor, const std::vector<std::string>& labels, int current, float scale,
                   const ThemeFonts& fonts, void (*inside)()) {
    // From the game's MsgWinSelWin / LSelWinFukidashiBtn (1920 px; design px are 2/3 of them). Its BtnNum animation
    // picks the balloon by the number of choices: a pill for 1, SelWinBase3S for 2-3 (one lobe), 4S for 4-5 (two),
    // 6S for 6-7 (three); their visible sizes measured from a render, the waists between lobes 18 px (4S) and 15 px
    // (6S) in from the sides. Choices are 82 px apart, 76 from 6 on (N_SelBtn's -6 px steps); the text 40.8 px Seurat
    // (the rows' size), 84 design px in (a 3.0.3 capture); the mark 32 x 1.12 px (23.9) centred 15 px (10) under the
    // text's centre, 5 px past the text each side. The game shows 7 at most: more scroll inside the 7's balloon.
    static const float kSize[8][2] = {{444, 176}, {444, 176}, {554, 300}, {594, 360},
                                      {610, 398}, {610, 502}, {610, 576}, {610, 646}};
    const float s = scale, u = s / 1.5f, side = 84.0f * s, mark_h = 23.9f * s, mark_dy = 10.0f * s, mark_x = 5.0f * s;
    const int shown = std::clamp(int(labels.size()), 1, 7), lobes = shown <= 3 ? 1 : shown <= 5 ? 2 : 3;
    const float pitch = (shown >= 6 ? 76.0f : 82.0f) * u, indent = (lobes == 2 ? 18.0f : 15.0f) * u;
    ImFont* f = fonts.large ? fonts.large : ImGui::GetFont();
    const float fs = f->FontSize * ImGui::GetIO().FontGlobalScale;
    float tw = 0;
    for (const std::string& l : labels) tw = std::max(tw, f->CalcTextSizeA(fs, FLT_MAX, 0, l.c_str()).x);
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    const float bw = std::max(kSize[shown][0] * u, tw + side * 2), h = std::min(kSize[shown][1] * u, ds.y - 24.0f * s);
    const float top = (h - pitch * float(shown)) * 0.5f;
    // Under the value, or as low as it stays on the screen.
    ImGui::SetNextWindowPos(ImVec2(anchor.x, std::max(0.0f, std::min(anchor.y, ds.y - h - 12.0f * s))),
                            ImGuiCond_Appearing, ImVec2(1, 0));
    ImGui::SetNextWindowSize(ImVec2(bw, h));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));  // popped last, after the choices
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const bool open = ImGui::BeginPopup(id, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    if (!open) return ImGui::PopStyleVar(), -1;  // the item spacing stays 0 for the choices
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
    // The lobes: superellipses the balloon's width (exponent 3.1 for the pill, 2.6 for the others: fitted to the
    // measured outlines), stacked from its top to its bottom and overlapping so the waists come `indent` in.
    const float e = shown == 1 ? 3.1f : 2.6f, half = ws.x * 0.5f;
    float lobe = ws.y;
    if (lobes > 1) {
        auto waist_in = [&](float hl) {  // how far in from the sides the waist lies for lobes hl tall
            const float d = (ws.y - hl) / float(2 * (lobes - 1)), v = std::min(1.0f, 2 * d / hl);
            return half - half * std::pow(1 - std::pow(v, e), 1 / e);
        };
        float lo = ws.y / float(lobes), hi = ws.y;
        for (int i = 0; i < 30; i++) (waist_in((lo + hi) * 0.5f) > indent ? lo : hi) = (lo + hi) * 0.5f;
        lobe = (lo + hi) * 0.5f;
    }
    for (int l = 0; l < lobes; l++) {
        const float cy = wp.y + lobe * 0.5f + (lobes > 1 ? (ws.y - lobe) * float(l) / float(lobes - 1) : 0);
        Poly lp;
        for (int i = 0; i < 64; i++) {
            const float t = IM_PI * 2 * float(i) / 64, ct = std::cos(t), st = std::sin(t);
            lp.push_back(ImVec2(wp.x + half + half * std::copysign(std::pow(std::fabs(ct), 2 / e), ct),
                                cy + lobe * 0.5f * std::copysign(std::pow(std::fabs(st), 2 / e), st)));
        }
        dl->AddConvexPolyFilled(lp.data(), int(lp.size()), kHzBalloon);
    }
    const bool pointer = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows), driving = hz_nav_driving();
    int picked = -1;
    // The choices in a band of exactly `shown` slots: a longer list scrolls inside it a whole choice at a time, so none
    // shows cut in half or reaches the balloon's curved top and bottom.
    ImGui::SetCursorPos(ImVec2(0, top));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##choices", ImVec2(ws.x, pitch * float(shown)), ImGuiChildFlags_NavFlattened,
                      ImGuiWindowFlags_NoScrollbar);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, IM_COL32(0, 0, 0, 0));  // the mark shows the focused choice
    dl = ImGui::GetWindowDrawList();
    for (size_t k = 0; k < labels.size(); k++) {
        ImGui::PushID(int(k));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##c", ImVec2(ws.x, pitch), ImGuiButtonFlags_EnableNav)) picked = int(k);
        if (int(k) == current) ImGui::SetItemDefaultFocus();
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        // One choice lit: the focused one while a controller drives, else the hovered one (the focused one while the
        // pointer is elsewhere).
        const bool lit = driving ? ImGui::IsItemFocused() : ImGui::IsItemHovered() || (!pointer && ImGui::IsItemFocused());
        const char* t = labels[k].c_str();
        const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, t);
        const float cy = p.y + pitch * 0.5f, x = p.x + side;
        if (lit)
            dl->AddRectFilled(ImVec2(x - mark_x, cy + mark_dy - mark_h * 0.5f),
                              ImVec2(x + ts.x + mark_x, cy + mark_dy + mark_h * 0.5f), kHzChoiceMark, mark_h * 0.5f);
        dl->AddText(f, fs, ImVec2(std::round(x), std::round(cy - ts.y * 0.5f)), kHzChoiceText, t);
        ImGui::PopID();
    }
    if (inside) inside();
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        ImGui::SetScrollY(std::min(ImGui::GetScrollMaxY(), std::round(ImGui::GetScrollY() / pitch) * pitch));
    ImGui::PopStyleColor();  // the nav cursor's
    ImGui::EndChild();
    ImGui::PopStyleVar(2);  // the child's padding, the choices' spacing
    ImGui::PopStyleColor();
    if (picked >= 0) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return picked;
}

void hz_icon(ImDrawList* dl, int icon, ImVec2 c, float size, ImU32 col, int turns) {
    if (!draw_baked(dl, icon, c, size, col, turns)) theme_icon(dl, icon, c, size * 0.4f, col);
}

namespace {

// A key's mark in a key guide: a disc with one or two letters, else a key cap as wide as its name; none for "".
float key_mark_w(const char* key, float scale) {
    if (!*key) return 0;
    return std::strlen(key) <= 2 ? 30.0f * scale : ImGui::CalcTextSize(key).x * 0.85f + 14.0f * scale;
}

// From the pill's left edge to its text: the mark and the space after it, or the padding alone.
float key_text_x(const char* key, float scale) { return *key ? 9.0f * scale + key_mark_w(key, scale) + 20.0f * scale : 18.0f * scale; }

}  // namespace

float hz_key_guide_width(const char* key, const char* label, float scale, const ThemeFonts& fonts) {
    ImFont* f = fonts.large ? fonts.large : ImGui::GetFont();
    const float tw = f->CalcTextSizeA(f->FontSize * ImGui::GetIO().FontGlobalScale * 0.882f, FLT_MAX, 0, label).x;  // the reference's 36 px of 40.8
    return key_text_x(key, scale) + tw + (*key ? 12.0f : 18.0f) * scale;
}

bool hz_key_guide(const char* key, const char* label, ImVec2 right, float scale, const ThemeFonts& fonts,
                  float* width, bool nav) {
    const float w = hz_key_guide_width(key, label, scale, fonts), h = 42.0f * scale;
    const ImVec2 a(right.x - w, right.y - h * 0.5f), b(right.x, right.y + h * 0.5f);
    ImGui::SetCursorScreenPos(a);
    ImGui::PushID(key);
    ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));
    const bool clicked = ImGui::InvisibleButton(label, ImVec2(w, h), nav ? ImGuiButtonFlags_EnableNav : 0);
    ImGui::PopStyleColor();
    const float t = theme_hover();
    const bool down = ImGui::IsItemActive(), focus = theme_nav_focused();
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, theme_shade(kHzHeader, down ? 0.9f : 1.0f + 0.12f * t), h * 0.5f);
    if (focus) dl->AddRect(a, b, kHzTabSel, h * 0.5f, 0, 3.0f * scale);
    const float mw = key_mark_w(key, scale), mx = a.x + 9.0f * scale;
    ImFont* body = ImGui::GetFont();
    const float ks = ImGui::GetFontSize() * 0.85f;
    const ImVec2 kts = body->CalcTextSizeA(ks, FLT_MAX, 0, key);
    if (*key) {
        if (std::strlen(key) <= 2) dl->AddCircleFilled(ImVec2(mx + mw * 0.5f, right.y), mw * 0.5f, kHzStrip, 32);
        else dl->AddRectFilled(ImVec2(mx, right.y - 15.0f * scale), ImVec2(mx + mw, right.y + 15.0f * scale), kHzStrip,
                               8.0f * scale);
        dl->AddText(body, ks, ImVec2(std::round(mx + (mw - kts.x) * 0.5f), std::round(right.y - kts.y * 0.5f)),
                    kHzHeader, key);
    }
    ImFont* f = fonts.large ? fonts.large : body;
    const float fs = f->FontSize * ImGui::GetIO().FontGlobalScale * 0.882f;
    const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0, label);
    dl->AddText(f, fs, ImVec2(std::round(a.x + key_text_x(key, scale)), std::round(right.y - ts.y * 0.5f)), kHzStrip,
                label);
    if (width) *width = w;
    return clicked;
}

void hz_wordmark(ImDrawList* dl, const ThemeFonts& fonts, ImVec2 right_cy, const char* text, float scale) {
    ImFont* f = fonts.wordmark ? fonts.wordmark : fonts.title;
    if (!f) return;
    const float fs = 77.0f * scale, tracking = 2.67f * scale, slant = 0.2f, heavy = 0.67f * scale;
    float w = 0;
    for (const char* c = text; *c; c++) w += f->CalcTextSizeA(fs, FLT_MAX, 0, c, c + 1).x + tracking;
    w -= tracking;
    const float h = fs;
    const float x0 = right_cy.x - w - slant * h * 0.5f, y0 = right_cy.y - h * 0.5f;
    const int start = dl->VtxBuffer.Size;
    for (float dx : {-heavy, 0.0f, heavy}) {  // heavier than the face: drawn three times across
        float x = x0 + dx;
        for (const char* c = text; *c; c++) {
            dl->AddText(f, fs, ImVec2(x, y0), kHzStrip, c, c + 1);
            x += f->CalcTextSizeA(fs, FLT_MAX, 0, c, c + 1).x + tracking;
        }
    }
    for (int i = start; i < dl->VtxBuffer.Size; i++) dl->VtxBuffer[i].pos.x += slant * (right_cy.y - dl->VtxBuffer[i].pos.y);
}

}  // namespace nx::ui
