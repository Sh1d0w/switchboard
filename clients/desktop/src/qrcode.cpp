#include "qrcode.h"

#include <QPainter>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

// The encoder follows ISO/IEC 18004 as Project Nayuki's QR Code generator lays it out:
// byte mode, error correction level M only.

namespace {

// error correction codewords per block, and blocks, for level M (index: version)
const int kEccPerBlock[41] = {-1, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26,
                              26, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28};
const int kBlocks[41] = {-1, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10, 10, 11, 13, 14, 16,
                         17, 17, 18, 20, 21, 23, 25, 26, 28, 29, 31, 33, 35, 37, 38, 40, 43, 45, 47, 49};

int rawModules(int ver) {
    int r = (16 * ver + 128) * ver + 64;
    if (ver >= 2) {
        const int align = ver / 7 + 2;
        r -= (25 * align - 10) * align - 55;
        if (ver >= 7)
            r -= 36;
    }
    return r;
}

int dataCodewords(int ver) { return rawModules(ver) / 8 - kEccPerBlock[ver] * kBlocks[ver]; }

uint8_t gfMul(uint8_t x, uint8_t y) {
    int z = 0;
    for (int i = 7; i >= 0; --i) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((y >> i) & 1) * x;
    }
    return uint8_t(z);
}

std::vector<uint8_t> rsDivisor(int degree) {
    std::vector<uint8_t> r(degree);
    r[degree - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (size_t j = 0; j < r.size(); ++j) {
            r[j] = gfMul(r[j], root);
            if (j + 1 < r.size())
                r[j] ^= r[j + 1];
        }
        root = gfMul(root, 0x02);
    }
    return r;
}

std::vector<uint8_t> rsRemainder(const std::vector<uint8_t> &data, const std::vector<uint8_t> &divisor) {
    std::vector<uint8_t> r(divisor.size());
    for (uint8_t b : data) {
        const uint8_t factor = b ^ r[0];
        r.erase(r.begin());
        r.push_back(0);
        for (size_t i = 0; i < r.size(); ++i)
            r[i] ^= gfMul(divisor[i], factor);
    }
    return r;
}

struct Grid {
    int size;
    std::vector<char> dark, fixed; // fixed: a function pattern, never data or masked
    explicit Grid(int s) : size(s), dark(s * s), fixed(s * s) {}
    bool at(int x, int y) const { return dark[y * size + x]; }
    void put(int x, int y, bool d) {
        dark[y * size + x] = d;
        fixed[y * size + x] = 1;
    }
};

bool bit(long v, int i) { return (v >> i) & 1; }

void drawFormat(Grid &g, int mask) {
    const int data = 0 << 3 | mask; // (level M's format bits are 00)
    int rem = data;
    for (int i = 0; i < 10; ++i)
        rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    const int bits = (data << 10 | rem) ^ 0x5412;
    const int n = g.size;
    for (int i = 0; i <= 5; ++i)
        g.put(8, i, bit(bits, i));
    g.put(8, 7, bit(bits, 6));
    g.put(8, 8, bit(bits, 7));
    g.put(7, 8, bit(bits, 8));
    for (int i = 9; i < 15; ++i)
        g.put(14 - i, 8, bit(bits, i));
    for (int i = 0; i < 8; ++i)
        g.put(n - 1 - i, 8, bit(bits, i));
    for (int i = 8; i < 15; ++i)
        g.put(8, n - 15 + i, bit(bits, i));
    g.put(8, n - 8, true); // the dark module
}

void drawFunctions(Grid &g, int ver) {
    const int n = g.size;
    for (int i = 0; i < n; ++i) { // timing
        g.put(6, i, i % 2 == 0);
        g.put(i, 6, i % 2 == 0);
    }
    for (auto [cx, cy] : {std::pair{3, 3}, {n - 4, 3}, {3, n - 4}}) // finders, with their separators
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx) {
                const int x = cx + dx, y = cy + dy, d = std::max(std::abs(dx), std::abs(dy));
                if (x >= 0 && x < n && y >= 0 && y < n)
                    g.put(x, y, d != 2 && d != 4);
            }
    if (ver > 1) { // alignment patterns
        const int count = ver / 7 + 2;
        const int step = (ver * 8 + count * 3 + 5) / (count * 4 - 4) * 2;
        std::vector<int> pos{6};
        for (int i = 0, p = n - 7; i < count - 1; ++i, p -= step)
            pos.insert(pos.begin() + 1, p);
        for (int i = 0; i < count; ++i)
            for (int j = 0; j < count; ++j) {
                if ((i == 0 && j == 0) || (i == 0 && j == count - 1) || (i == count - 1 && j == 0))
                    continue; // (the finders' corners)
                for (int dy = -2; dy <= 2; ++dy)
                    for (int dx = -2; dx <= 2; ++dx)
                        g.put(pos[i] + dx, pos[j] + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
            }
    }
    drawFormat(g, 0); // (reserved now, written with the mask)
    if (ver >= 7) {
        int rem = ver;
        for (int i = 0; i < 12; ++i)
            rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
        const long bits = long(ver) << 12 | rem;
        for (int i = 0; i < 18; ++i) {
            const int a = n - 11 + i % 3, b = i / 3;
            g.put(a, b, bit(bits, i));
            g.put(b, a, bit(bits, i));
        }
    }
}

bool masked(int mask, int x, int y) {
    switch (mask) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

void applyMask(Grid &g, int mask) {
    for (int y = 0; y < g.size; ++y)
        for (int x = 0; x < g.size; ++x)
            if (!g.fixed[y * g.size + x] && masked(mask, x, y))
                g.dark[y * g.size + x] ^= 1;
}

// the standard's penalty: runs, 2×2 blocks, finder look-alikes, and the balance of dark
long penalty(const Grid &g) {
    const int n = g.size;
    long p = 0;
    auto line = [&](auto get) {
        for (int a = 0; a < n; ++a) {
            int run = 1;
            for (int b = 1; b <= n; ++b) {
                if (b < n && get(a, b) == get(a, b - 1)) {
                    ++run;
                    continue;
                }
                if (run >= 5)
                    p += 3 + (run - 5);
                run = 1;
            }
            for (int b = 0; b + 11 <= n; ++b) { // 1011101 with four light on one side
                static const bool pat[7] = {1, 0, 1, 1, 1, 0, 1};
                bool before = true, after = true;
                for (int k = 0; k < 7; ++k) {
                    before = before && get(a, b + 4 + k) == pat[k];
                    after = after && get(a, b + k) == pat[k];
                }
                bool lightBefore = true, lightAfter = true;
                for (int k = 0; k < 4; ++k) {
                    lightBefore = lightBefore && !get(a, b + k);
                    lightAfter = lightAfter && !get(a, b + 7 + k);
                }
                if ((before && lightBefore) || (after && lightAfter))
                    p += 40;
            }
        }
    };
    line([&](int y, int x) { return g.at(x, y); });
    line([&](int x, int y) { return g.at(x, y); });
    int dark = 0;
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            dark += g.at(x, y);
            if (x + 1 < n && y + 1 < n) {
                const bool c = g.at(x, y);
                if (g.at(x + 1, y) == c && g.at(x, y + 1) == c && g.at(x + 1, y + 1) == c)
                    p += 3;
            }
        }
    const int total = n * n;
    p += ((std::abs(dark * 20 - total * 10) + total - 1) / total - 1) * 10;
    return p;
}

} // namespace

QVector<bool> QrCode::encode(const QByteArray &data, int *size) {
    *size = 0;
    int ver = 1;
    for (; ver <= 40; ++ver)
        if (4 + (ver < 10 ? 8 : 16) + 8 * data.size() <= dataCodewords(ver) * 8)
            break;
    if (ver > 40)
        return {};
    // the bit stream: byte mode, the length, the bytes, a terminator, then padding
    std::vector<bool> bits;
    auto append = [&](long v, int n) {
        for (int i = n - 1; i >= 0; --i)
            bits.push_back(bit(v, i));
    };
    append(0x4, 4);
    append(data.size(), ver < 10 ? 8 : 16);
    for (char c : data)
        append(uint8_t(c), 8);
    const size_t capacity = size_t(dataCodewords(ver)) * 8;
    append(0, int(std::min<size_t>(4, capacity - bits.size())));
    append(0, int((8 - bits.size() % 8) % 8));
    for (uint8_t pad = 0xEC; bits.size() < capacity; pad ^= 0xEC ^ 0x11)
        append(pad, 8);
    std::vector<uint8_t> words(bits.size() / 8);
    for (size_t i = 0; i < bits.size(); ++i)
        words[i >> 3] |= bits[i] << (7 - (i & 7));

    // error correction per block, interleaved
    const int blocks = kBlocks[ver], ecc = kEccPerBlock[ver], raw = rawModules(ver) / 8;
    const int shortBlocks = blocks - raw % blocks, shortLen = raw / blocks;
    const std::vector<uint8_t> divisor = rsDivisor(ecc);
    std::vector<std::vector<uint8_t>> parts;
    for (int i = 0, k = 0; i < blocks; ++i) {
        const int len = shortLen - ecc + (i < shortBlocks ? 0 : 1);
        std::vector<uint8_t> dat(words.begin() + k, words.begin() + k + len);
        k += len;
        const std::vector<uint8_t> rem = rsRemainder(dat, divisor);
        if (i < shortBlocks)
            dat.push_back(0);
        dat.insert(dat.end(), rem.begin(), rem.end());
        parts.push_back(dat);
    }
    std::vector<uint8_t> all;
    for (int i = 0; i < int(parts[0].size()); ++i)
        for (int j = 0; j < blocks; ++j)
            if (i != shortLen - ecc || j >= shortBlocks)
                all.push_back(parts[j][i]);

    // the modules: function patterns, then the codewords in the zigzag
    Grid g(ver * 4 + 17);
    drawFunctions(g, ver);
    size_t i = 0;
    for (int right = g.size - 1; right >= 1; right -= 2) {
        if (right == 6)
            right = 5;
        for (int vert = 0; vert < g.size; ++vert)
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                const bool upward = ((right + 1) & 2) == 0;
                const int y = upward ? g.size - 1 - vert : vert;
                if (!g.fixed[y * g.size + x] && i < all.size() * 8) {
                    g.dark[y * g.size + x] = bit(all[i >> 3], 7 - int(i & 7));
                    ++i;
                }
            }
    }
    // the mask with the least penalty
    int best = 0;
    long bestPenalty = -1;
    for (int m = 0; m < 8; ++m) {
        Grid t = g;
        applyMask(t, m);
        drawFormat(t, m);
        if (const long p = penalty(t); bestPenalty < 0 || p < bestPenalty) {
            best = m;
            bestPenalty = p;
        }
    }
    applyMask(g, best);
    drawFormat(g, best);
    *size = g.size;
    QVector<bool> out(g.size * g.size);
    for (int k = 0; k < out.size(); ++k)
        out[k] = g.dark[k];
    return out;
}

QrCode::QrCode(QQuickItem *parent) : QQuickPaintedItem(parent) { setAntialiasing(false); }

void QrCode::setText(const QString &text) {
    if (text == m_text)
        return;
    m_text = text;
    m_modules = encode(text.toUtf8(), &m_size);
    emit textChanged();
    update();
}

void QrCode::paint(QPainter *painter) {
    const int side = int(std::min(width(), height()));
    painter->fillRect(QRectF(0, 0, width(), height()), Qt::white);
    if (m_size == 0)
        return;
    const int span = m_size + 8; // (four modules of quiet zone on each side)
    const int px = std::max(1, side / span);
    const int x0 = int(width() - px * m_size) / 2, y0 = int(height() - px * m_size) / 2;
    for (int y = 0; y < m_size; ++y)
        for (int x = 0; x < m_size; ++x)
            if (m_modules[y * m_size + x])
                painter->fillRect(x0 + x * px, y0 + y * px, px, px, Qt::black);
}
