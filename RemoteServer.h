#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>

// Compact, dependency-free ISO/IEC 18004 QR Code Model 2 encoder
// Byte mode, ECC Level L, Versions 1..4 (up to 78 bytes - plenty for LAN remote URLs)
class SimpleQrCode
{
public:
    int size = 0;
    std::vector<uint8_t> modules; // row-major, 1 = dark, 0 = light

    bool get(int x, int y) const
    {
        if (x < 0 || y < 0 || x >= size || y >= size)
            return false;
        return modules[static_cast<size_t>(y * size + x)] != 0;
    }

    static SimpleQrCode encode(const std::string& text)
    {
        struct VersionSpec
        {
            int version;
            int size;
            int dataCodewords;
            int ecCodewords;
            int alignCenter; // 0 for none
        };

        static constexpr VersionSpec specs[] = {
            { 1, 21, 19,  7,  0 },
            { 2, 25, 34, 10, 18 },
            { 3, 29, 55, 15, 22 },
            { 4, 33, 80, 20, 26 }
        };

        const int len = static_cast<int>(text.size());
        const VersionSpec* spec = nullptr;
        for (const auto& s : specs)
        {
            // Byte mode overhead: 4-bit mode + 8-bit count + 8*len bits <= dataCodewords * 8
            if (len + 2 <= s.dataCodewords)
            {
                spec = &s;
                break;
            }
        }

        SimpleQrCode out;
        if (spec == nullptr)
            return out;

        out.size = spec->size;
        out.modules.assign(static_cast<size_t>(out.size * out.size), 0);

        // 1. Build bit stream: Byte mode (0100), 8-bit length, payload bytes
        std::vector<uint8_t> bits;
        bits.reserve(static_cast<size_t>(spec->dataCodewords * 8));
        auto pushBits = [&](uint32_t value, int count)
        {
            for (int i = count - 1; i >= 0; --i)
                bits.push_back(static_cast<uint8_t>((value >> i) & 1u));
        };

        pushBits(0b0100, 4);
        pushBits(static_cast<uint32_t>(len), 8);
        for (unsigned char ch : text)
            pushBits(static_cast<uint32_t>(ch), 8);

        const int totalDataBits = spec->dataCodewords * 8;
        const int terminator = std::min(4, totalDataBits - static_cast<int>(bits.size()));
        pushBits(0, terminator);
        while ((bits.size() % 8) != 0)
            bits.push_back(0);

        std::vector<uint8_t> codewords;
        codewords.reserve(static_cast<size_t>(spec->dataCodewords + spec->ecCodewords));
        for (size_t i = 0; i < bits.size(); i += 8)
        {
            uint8_t b = 0;
            for (int j = 0; j < 8; ++j)
                b = static_cast<uint8_t>((b << 1) | bits[i + static_cast<size_t>(j)]);
            codewords.push_back(b);
        }

        static constexpr uint8_t padBytes[2] = { 0xEC, 0x11 };
        int padIdx = 0;
        while (static_cast<int>(codewords.size()) < spec->dataCodewords)
        {
            codewords.push_back(padBytes[padIdx]);
            padIdx ^= 1;
        }

        // 2. Reed-Solomon ECC (GF(256) with primitive polynomial 0x11D)
        const auto ec = computeReedSolomon(codewords, spec->ecCodewords);
        codewords.insert(codewords.end(), ec.begin(), ec.end());

        // 3. Place function patterns and mark reserved cells
        const int sz = spec->size;
        std::vector<uint8_t> base(static_cast<size_t>(sz * sz), 0);
        std::vector<uint8_t> isFunc(static_cast<size_t>(sz * sz), 0);

        auto setFunc = [&](int x, int y, bool dark)
        {
            if (x >= 0 && y >= 0 && x < sz && y < sz)
            {
                const size_t idx = static_cast<size_t>(y * sz + x);
                base[idx] = dark ? 1 : 0;
                isFunc[idx] = 1;
            }
        };

        auto drawFinder = [&](int ox, int oy)
        {
            for (int dy = -1; dy <= 7; ++dy)
            {
                for (int dx = -1; dx <= 7; ++dx)
                {
                    const int x = ox + dx;
                    const int y = oy + dy;
                    if (x < 0 || y < 0 || x >= sz || y >= sz)
                        continue;
                    const bool inOuter = (dx >= 0 && dx <= 6 && dy >= 0 && dy <= 6);
                    bool dark = false;
                    if (inOuter)
                    {
                        const int dist = std::max(std::abs(dx - 3), std::abs(dy - 3));
                        dark = (dist != 2);
                    }
                    setFunc(x, y, dark);
                }
            }
        };

        drawFinder(0, 0);
        drawFinder(sz - 7, 0);
        drawFinder(0, sz - 7);

        // Timing patterns
        for (int i = 8; i < sz - 8; ++i)
        {
            setFunc(i, 6, (i % 2) == 0);
            setFunc(6, i, (i % 2) == 0);
        }

        // Alignment pattern (Versions 2..4 have single non-overlapping center)
        if (spec->alignCenter > 0)
        {
            const int cx = spec->alignCenter;
            const int cy = spec->alignCenter;
            for (int dy = -2; dy <= 2; ++dy)
            {
                for (int dx = -2; dx <= 2; ++dx)
                {
                    const int dist = std::max(std::abs(dx), std::abs(dy));
                    setFunc(cx + dx, cy + dy, dist != 1);
                }
            }
        }

        // Reserve format info areas and dark module
        for (int i = 0; i <= 8; ++i)
        {
            if (i != 6)
            {
                setFunc(i, 8, false);
                setFunc(8, i, false);
            }
        }
        for (int i = 0; i < 8; ++i)
            setFunc(sz - 1 - i, 8, false);
        for (int i = 0; i < 7; ++i)
            setFunc(8, sz - 1 - i, false);
        setFunc(8, 4 * spec->version + 9, true); // always dark module

        // 4. Zig-zag data placement
        size_t bitPos = 0;
        const size_t totalBits = codewords.size() * 8;
        int x = sz - 1;
        bool upward = true;
        while (x > 0)
        {
            if (x == 6)
                --x; // skip vertical timing column

            for (int step = 0; step < sz; ++step)
            {
                const int y = upward ? (sz - 1 - step) : step;
                for (int col = 0; col < 2; ++col)
                {
                    const int xx = x - col;
                    const size_t idx = static_cast<size_t>(y * sz + xx);
                    if (isFunc[idx])
                        continue;
                    bool dark = false;
                    if (bitPos < totalBits)
                    {
                        const uint8_t byteVal = codewords[bitPos >> 3];
                        dark = ((byteVal >> (7 - (bitPos & 7))) & 1u) != 0;
                        ++bitPos;
                    }
                    base[idx] = dark ? 1 : 0;
                }
            }
            x -= 2;
            upward = !upward;
        }

        // 5. Evaluate all 8 mask patterns and choose lowest ISO penalty
        int bestMask = 0;
        int bestPenalty = 1 << 30;
        std::vector<uint8_t> bestGrid;

        for (int mask = 0; mask < 8; ++mask)
        {
            auto grid = base;
            for (int y = 0; y < sz; ++y)
            {
                for (int xx = 0; xx < sz; ++xx)
                {
                    const size_t idx = static_cast<size_t>(y * sz + xx);
                    if (isFunc[idx])
                        continue;
                    if (maskCondition(mask, xx, y))
                        grid[idx] ^= 1u;
                }
            }
            applyFormatBits(grid, sz, mask);
            const int penalty = computePenalty(grid, sz);
            if (penalty < bestPenalty)
            {
                bestPenalty = penalty;
                bestMask = mask;
                bestGrid = std::move(grid);
            }
        }

        (void) bestMask;
        out.modules = std::move(bestGrid);
        return out;
    }

private:
    static uint8_t gfMul(uint8_t x, uint8_t y)
    {
        uint8_t z = 0;
        for (int i = 7; i >= 0; --i)
        {
            z = static_cast<uint8_t>((z << 1) ^ ((z >> 7) * 0x11Du));
            z ^= static_cast<uint8_t>(((y >> i) & 1u) * x);
        }
        return z;
    }

    static std::vector<uint8_t> computeReedSolomon(const std::vector<uint8_t>& data, int ecLen)
    {
        std::vector<uint8_t> gen(static_cast<size_t>(ecLen), 0);
        gen[static_cast<size_t>(ecLen - 1)] = 1;
        uint8_t root = 1;
        for (int i = 0; i < ecLen; ++i)
        {
            for (int j = 0; j < ecLen; ++j)
            {
                gen[static_cast<size_t>(j)] = gfMul(gen[static_cast<size_t>(j)], root);
                if (j + 1 < ecLen)
                    gen[static_cast<size_t>(j)] ^= gen[static_cast<size_t>(j + 1)];
            }
            root = gfMul(root, 0x02);
        }

        std::vector<uint8_t> rem(static_cast<size_t>(ecLen), 0);
        for (uint8_t b : data)
        {
            const uint8_t factor = static_cast<uint8_t>(b ^ rem[0]);
            rem.erase(rem.begin());
            rem.push_back(0);
            for (int j = 0; j < ecLen; ++j)
                rem[static_cast<size_t>(j)] ^= gfMul(gen[static_cast<size_t>(j)], factor);
        }
        return rem;
    }

    static bool maskCondition(int mask, int x, int y)
    {
        switch (mask)
        {
            case 0: return ((x + y) % 2) == 0;
            case 1: return (y % 2) == 0;
            case 2: return (x % 3) == 0;
            case 3: return ((x + y) % 3) == 0;
            case 4: return (((y / 2) + (x / 3)) % 2) == 0;
            case 5: return ((x * y) % 2 + (x * y) % 3) == 0;
            case 6: return ((((x * y) % 2) + ((x * y) % 3)) % 2) == 0;
            case 7: return ((((x + y) % 2) + ((x * y) % 3)) % 2) == 0;
            default: return false;
        }
    }

    static void applyFormatBits(std::vector<uint8_t>& grid, int sz, int mask)
    {
        // ECC Level L = 01
        const int data = (1 << 3) | mask;
        int rem = data;
        for (int i = 0; i < 10; ++i)
            rem = (rem << 1) ^ (((rem >> 9) & 1) * 0x537);
        const int bits = ((data << 10) | rem) ^ 0x5412;

        auto bit = [&](int i) -> uint8_t { return static_cast<uint8_t>((bits >> i) & 1); };
        auto set = [&](int x, int y, uint8_t v) { grid[static_cast<size_t>(y * sz + x)] = v; };

        for (int i = 0; i <= 5; ++i)
            set(8, i, bit(i));
        set(8, 7, bit(6));
        set(8, 8, bit(7));
        set(7, 8, bit(8));
        for (int i = 9; i < 15; ++i)
            set(14 - i, 8, bit(i));

        for (int i = 0; i < 8; ++i)
            set(sz - 1 - i, 8, bit(i));
        for (int i = 8; i < 15; ++i)
            set(8, sz - 15 + i, bit(i));
    }

    static int computePenalty(const std::vector<uint8_t>& g, int sz)
    {
        int score = 0;
        auto at = [&](int x, int y) { return g[static_cast<size_t>(y * sz + x)]; };

        // N1: adjacent same-color runs
        for (int y = 0; y < sz; ++y)
        {
            int run = 1;
            for (int x = 1; x < sz; ++x)
            {
                if (at(x, y) == at(x - 1, y))
                {
                    ++run;
                    if (run == 5) score += 3;
                    else if (run > 5) score += 1;
                }
                else run = 1;
            }
        }
        for (int x = 0; x < sz; ++x)
        {
            int run = 1;
            for (int y = 1; y < sz; ++y)
            {
                if (at(x, y) == at(x, y - 1))
                {
                    ++run;
                    if (run == 5) score += 3;
                    else if (run > 5) score += 1;
                }
                else run = 1;
            }
        }

        // N2: 2x2 blocks
        for (int y = 0; y + 1 < sz; ++y)
            for (int x = 0; x + 1 < sz; ++x)
            {
                const uint8_t c = at(x, y);
                if (c == at(x + 1, y) && c == at(x, y + 1) && c == at(x + 1, y + 1))
                    score += 3;
            }

        // N4: dark balance
        int darkCount = 0;
        for (uint8_t v : g)
            darkCount += v;
        const int total = sz * sz;
        const int k = std::abs(darkCount * 20 - total * 10) / total;
        score += k * 10;
        return score;
    }
};

#ifndef ROYAL_QR_ONLY_TEST

#include <JuceHeader.h>
#include <atomic>
#include <functional>

class RoyalRemoteServer final : private juce::Thread
{
public:
    struct Callbacks
    {
        std::function<juce::String()> getStateJson;
        std::function<void(const juce::String& key, const juce::String& value)> setParam;
    };

    explicit RoyalRemoteServer(Callbacks cb)
        : juce::Thread("RoyalRemoteServer"), callbacks(std::move(cb))
    {
        // Generate a short 6-char access token for this session
        static constexpr char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
        juce::Random rng(juce::Time::currentTimeMillis());
        token = "";
        for (int i = 0; i < 6; ++i)
            token += alphabet[rng.nextInt(static_cast<int>(sizeof(alphabet) - 1))];
    }

    ~RoyalRemoteServer() override
    {
        stopServer();
    }

    bool startServer()
    {
        if (isThreadRunning())
            return true;

        localIp = detectLanIp();
        boundPort = 0;
        for (int port = 8080; port <= 8090; ++port)
        {
            if (listener.createListener(port, "0.0.0.0"))
            {
                boundPort = port;
                break;
            }
        }

        if (boundPort == 0)
            return false;

        remoteUrl = "http://" + localIp + ":" + juce::String(boundPort) + "/?t=" + token;
        running.store(true);
        startThread();
        return true;
    }

    void stopServer()
    {
        running.store(false);
        listener.close();
        signalThreadShouldExit();
        waitForThreadToExit(1500);
    }

    bool isRunning() const { return running.load() && boundPort > 0; }
    juce::String getUrl() const { return remoteUrl; }
    juce::String getLocalIp() const { return localIp; }
    int getPort() const { return boundPort; }

    static juce::String detectLanIp()
    {
        juce::Array<juce::IPAddress> addrs;
        juce::IPAddress::findAllAddresses(addrs, false);

        juce::String best;
        int bestScore = -1;
        for (const auto& ip : addrs)
        {
            const auto s = ip.toString();
            if (s.contains(":") || s.startsWith("127.") || s.startsWith("169.254.") || s == "0.0.0.0")
                continue;

            int score = 1;
            if (s.startsWith("192.168.")) score = 3;
            else if (s.startsWith("10.")) score = 2;
            else if (s.startsWith("172.")) score = 2;

            if (score > bestScore)
            {
                bestScore = score;
                best = s;
            }
        }
        return best.isNotEmpty() ? best : "127.0.0.1";
    }

private:
    void run() override
    {
        while (!threadShouldExit() && running.load())
        {
            std::unique_ptr<juce::StreamingSocket> client(listener.waitForNextConnection());
            if (client == nullptr)
            {
                if (!running.load() || threadShouldExit())
                    break;
                juce::Thread::sleep(20);
                continue;
            }

            handleClient(*client);
            client->close();
        }
    }

    void handleClient(juce::StreamingSocket& client)
    {
        if (client.waitUntilReady(true, 1000) <= 0)
            return;

        char buf[4096] {};
        const int n = client.read(buf, sizeof(buf) - 1, false);
        if (n <= 0)
            return;

        const juce::String req = juce::String::fromUTF8(buf, n);
        const int lineEnd = req.indexOf("\r\n");
        const juce::String firstLine = (lineEnd > 0 ? req.substring(0, lineEnd) : req).trim();
        const auto parts = juce::StringArray::fromTokens(firstLine, " ", "");
        if (parts.size() < 2)
        {
            sendResponse(client, "400 Bad Request", "text/plain", "Bad Request");
            return;
        }

        const juce::String method = parts[0];
        const juce::String target = parts[1];
        const int qPos = target.indexOfChar('?');
        const juce::String path = (qPos >= 0) ? target.substring(0, qPos) : target;
        const juce::String query = (qPos >= 0) ? target.substring(qPos + 1) : "";

        const auto params = parseQuery(query);
        const juce::String reqToken = params["t"];

        if (path == "/favicon.ico")
        {
            sendResponse(client, "204 No Content", "text/plain", "");
            return;
        }

        if (reqToken != token)
        {
            sendResponse(client, "403 Forbidden", "text/plain; charset=utf-8",
                         "Unauthorized. Scan the QR code inside ROYAL AUDIO PROCESSOR.");
            return;
        }

        if (path == "/" || path == "/index.html")
        {
            sendResponse(client, "200 OK", "text/html; charset=utf-8", buildMobileHtml());
            return;
        }

        if (path == "/api/state" && method == "GET")
        {
            const juce::String json = callbacks.getStateJson ? callbacks.getStateJson() : "{}";
            sendResponse(client, "200 OK", "application/json; charset=utf-8", json);
            return;
        }

        if (path == "/api/set")
        {
            const juce::String k = params["k"];
            const juce::String v = params["v"];
            if (k.isNotEmpty() && callbacks.setParam)
            {
                juce::MessageManager::callAsync([fn = callbacks.setParam, k, v] { fn(k, v); });
            }
            sendResponse(client, "200 OK", "application/json; charset=utf-8", "{\"ok\":true}");
            return;
        }

        sendResponse(client, "404 Not Found", "text/plain", "Not Found");
    }

    static juce::StringPairArray parseQuery(const juce::String& query)
    {
        juce::StringPairArray out;
        for (const auto& pair : juce::StringArray::fromTokens(query, "&", ""))
        {
            const int eq = pair.indexOfChar('=');
            if (eq > 0)
            {
                const auto k = juce::URL::removeEscapeChars(pair.substring(0, eq));
                const auto v = juce::URL::removeEscapeChars(pair.substring(eq + 1));
                out.set(k, v);
            }
        }
        return out;
    }

    static void sendResponse(juce::StreamingSocket& client,
                             const juce::String& statusLine,
                             const juce::String& contentType,
                             const juce::String& body)
    {
        const auto utf8Body = body.toRawUTF8();
        const int bodyLen = static_cast<int>(body.getNumBytesAsUTF8());

        juce::String header;
        header << "HTTP/1.1 " << statusLine << "\r\n"
               << "Content-Type: " << contentType << "\r\n"
               << "Content-Length: " << bodyLen << "\r\n"
               << "Cache-Control: no-store\r\n"
               << "Connection: close\r\n\r\n";

        client.write(header.toRawUTF8(), static_cast<int>(header.getNumBytesAsUTF8()));
        if (bodyLen > 0)
            client.write(utf8Body, bodyLen);
    }

    juce::String buildMobileHtml() const
    {
        juce::String html;
        html += R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>ROYAL AUDIO V2.6 Remote</title>
<style>
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;padding:12px 12px 42px;background:#0b1120;color:#f8fafc;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif}
.hdr{display:flex;align-items:center;justify-content:space-between;margin-bottom:8px}
.title{font-size:15.5px;font-weight:800;letter-spacing:.5px}
.badge{font-size:11px;font-weight:700;padding:3px 9px;border-radius:999px;background:#1e293b;color:#86efac}
.status{font-size:11px;color:#94a3b8;background:#111827;border:1px solid #1e293b;border-radius:8px;padding:6px 10px;margin-bottom:8px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.meters-row{display:flex;gap:8px;margin-bottom:10px}
.meter-pill{flex:1;background:#111827;border:1px solid #334155;border-radius:10px;padding:7px 10px;display:flex;justify-content:space-between;align-items:center}
.meter-lbl{font-size:10.5px;font-weight:700;color:#94a3b8;letter-spacing:.6px}
.meter-val{font-size:14px;font-weight:800;font-variant-numeric:tabular-nums;color:#38bdf8}
.card{background:#172033;border:1px solid #334155;border-radius:12px;padding:12px;margin-bottom:10px}
.sec{font-size:11px;font-weight:700;color:#94a3b8;letter-spacing:.7px;margin-bottom:8px;display:flex;justify-content:space-between;align-items:center}
.row{display:flex;gap:6px;align-items:center}
.btn{flex:1;padding:10px 6px;border-radius:10px;border:1px solid #475569;background:#1e293b;color:#e2e8f0;font-weight:700;font-size:11.5px;cursor:pointer}
.btn.active{background:#0284c7;border-color:#38bdf8;color:#fff}
.btn.ch0.active{background:#0284c7;border-color:#38bdf8}
.btn.ch1.active{background:#059669;border-color:#34d399}
.btn.ch2.active{background:#d97706;border-color:#fbbf24}
.btn.danger{background:#dc2626;border-color:#f87171;color:#fff}
.btn.ok{background:#14532d;border-color:#22c55e;color:#dcfce7}
.btn.agc-on{background:#059669;border-color:#34d399;color:#fff}
.btn.pp-on{background:#7c3aed;border-color:#a78bfa;color:#fff}
.btn.fx-on{background:#0284c7;border-color:#38bdf8;color:#fff}
.fx-grid{display:grid;grid-template-columns:repeat(4,1fr);gap:6px;margin-bottom:10px}
.fx-grid .btn{padding:7px 4px;font-size:10.5px;border-radius:8px}
.presets{display:grid;grid-template-columns:repeat(2,1fr);gap:6px}
.presets .btn{padding:9px 6px;font-size:11.5px}
.sl-row{margin-bottom:10px}
.sl-row:last-child{margin-bottom:0}
.sl-top{display:flex;justify-content:space-between;align-items:center;font-size:12px;margin-bottom:4px;color:#cbd5e1}
.sl-val{color:#38bdf8;font-weight:700;font-variant-numeric:tabular-nums}
.ch-box{background:#0f172a;border:1px solid #263449;border-radius:10px;padding:9px 10px;margin-bottom:8px}
.ch-box:last-child{margin-bottom:0}
.ch-hdr{display:flex;justify-content:space-between;align-items:center;margin-bottom:4px}
.ch-name{font-size:11.5px;font-weight:800;letter-spacing:.5px}
.mute-btn{flex:0 0 42px;padding:4px 0;font-size:11px;border-radius:7px}
input[type=range]{width:100%;height:26px;accent-color:#38bdf8;margin:0}
.eq-grid{display:grid;grid-template-columns:repeat(1,1fr);gap:6px;max-height:360px;overflow-y:auto;padding-right:4px}
.eq-item{display:grid;grid-template-columns:46px 1fr 48px;gap:8px;align-items:center}
.eq-f{font-size:11px;color:#94a3b8;font-weight:600}
.eq-v{font-size:11px;color:#38bdf8;text-align:right;font-weight:700;font-variant-numeric:tabular-nums}
</style>
</head>
<body>
<div class="hdr">
  <div class="title">ROYAL AUDIO V2.6 REMOTE</div>
  <div class="badge" id="conn">CONNECTING</div>
</div>
<div class="status" id="status">Loading...</div>
<div class="meters-row">
  <div class="meter-pill"><span class="meter-lbl">LUFS (ST)</span><span class="meter-val" id="vLufs">-inf</span></div>
  <div class="meter-pill"><span class="meter-lbl">LIMITER GR</span><span class="meter-val" id="vGr" style="color:#fb923c">0.0 dB</span></div>
</div>

<div class="card">
  <div class="sec"><span>MIXER INPUTS (ALL SIMULTANEOUS)</span></div>
  <div id="mixerList"></div>
</div>

<div class="card">
  <div class="sec"><span>MASTER / OUTPUT</span></div>
  <div class="sl-row">
    <div class="sl-top"><span>OUT VOL</span><span class="sl-val" id="vOutVol" style="color:#4ade80">0.0 dB</span></div>
    <input type="range" id="outvol" min="-36" max="12" step="0.1" style="accent-color:#22c55e" oninput="onSlider('outvol',this.value)">
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>MASTER</span><span class="sl-val" id="vMaster" style="color:#fb7185">0.0 dB</span></div>
    <input type="range" id="master" min="-24" max="12" step="0.1" style="accent-color:#f43f5e" oninput="onSlider('master',this.value)">
  </div>
  <div class="row" style="margin-top:10px">
    <button class="btn" id="btnBypass" onclick="toggleBypass()">BYPASS: OFF</button>
    <button class="btn" onclick="send('flat','1')">FLAT (0 dB)</button>
    <button class="btn ok" onclick="send('save','1')">SAVE</button>
  </div>
</div>

<div class="card">
  <div class="sec"><span>EDIT CHANNEL (EQ / FX / AGC)</span></div>
  <div class="row">
    <button class="btn ch0" id="chBtn0" onclick="send('ch','0')">YOUTUBE</button>
    <button class="btn ch1" id="chBtn1" onclick="send('ch','1')">MIC</button>
    <button class="btn ch2" id="chBtn2" onclick="send('ch','2')">LINE IN</button>
  </div>
</div>

<div class="card">
  <div class="sec"><span id="agcTitle">PER-CHANNEL AGC</span><span class="sl-val" id="vAgcGain">0.0 dB</span></div>
  <div class="row" style="margin-bottom:8px">
    <button class="btn" id="btnAgc" onclick="toggleAgc()">AGC: OFF</button>
    <button class="btn" id="btnMb" onclick="toggleMb()">3-BAND: OFF</button>
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>LUFS AUTO TARGET</span><span class="sl-val" id="vAgcTarget">-14.0 dB</span></div>
    <input type="range" id="agctarget" min="-28" max="-6" step="0.5" oninput="onSlider('agctarget',this.value)">
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>AGC MAX BOOST</span><span class="sl-val" id="vAgcBoost">12.0 dB</span></div>
    <input type="range" id="agcboost" min="0" max="18" step="0.5" oninput="onSlider('agcboost',this.value)">
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>3-BAND LOW (&lt;XLO)</span><span class="sl-val" id="vMb0">-18.0 dB</span></div>
    <input type="range" id="mb0" min="-36" max="0" step="0.5" oninput="onSlider('mb0',this.value)">
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>3-BAND MID</span><span class="sl-val" id="vMb1">-18.0 dB</span></div>
    <input type="range" id="mb1" min="-36" max="0" step="0.5" oninput="onSlider('mb1',this.value)">
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>3-BAND HIGH (&gt;XHI)</span><span class="sl-val" id="vMb2">-18.0 dB</span></div>
    <input type="range" id="mb2" min="-36" max="0" step="0.5" oninput="onSlider('mb2',this.value)">
  </div>
</div>

<div class="card">
  <div class="sec"><span>SUBSONIC (24dB/OCT) / HPF / LPF</span></div>
  <div class="row" style="margin-bottom:8px">
)HTML";
        html += R"HTML(    <button class="btn" id="btnSub" onclick="toggleSub()">SUBSONIC: OFF</button>
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>SUBSONIC CUTOFF</span><span class="sl-val" id="vSubHz" style="color:#fbbf24">30 Hz</span></div>
    <input type="range" id="subhz" min="15" max="60" step="1" style="accent-color:#f59e0b" oninput="onSlider('subhz',this.value)">
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>HPF</span><span class="sl-val" id="vHpf">20 Hz</span></div>
    <input type="range" id="hpf" min="20" max="200" step="1" oninput="onSlider('hpf',this.value)">
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>LPF</span><span class="sl-val" id="vLpf">20000 Hz</span></div>
    <input type="range" id="lpf" min="4000" max="20000" step="50" oninput="onSlider('lpf',this.value)">
  </div>
</div>

<div class="card" id="bassCutCard">
  <div class="sec"><span id="bcTitle">BASS CUT (YT / LINE IN ONLY)</span></div>
  <div class="row" style="margin-bottom:8px">
    <button class="btn" id="btnBc" onclick="toggleBc()">BASS CUT: OFF</button>
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>FREQ (Hz)</span><span class="sl-val" id="vBcFreq" style="color:#2dd4bf">95 Hz</span></div>
    <input type="range" id="bcfreq" min="40" max="180" step="1" style="accent-color:#14b8a6" oninput="onSlider('bcfreq',this.value)">
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>CUT (dB)</span><span class="sl-val" id="vBcDb" style="color:#2dd4bf">-3.0 dB</span></div>
    <input type="range" id="bcdb" min="-18" max="0" step="0.1" style="accent-color:#14b8a6" oninput="onSlider('bcdb',this.value)">
  </div>
  <div class="sl-row">
    <div class="sl-top"><span>SLOPE Q</span><span class="sl-val" id="vBcQ" style="color:#2dd4bf">0.70</span></div>
    <input type="range" id="bcq" min="0.4" max="2.0" step="0.05" style="accent-color:#14b8a6" oninput="onSlider('bcq',this.value)">
  </div>
</div>

<div class="card">
  <div class="sec"><span>SOUND PRESETS</span></div>
  <div class="presets" id="presets"></div>
</div>

<div class="card">
  <div class="sec"><span>CHANNEL EFFECTS (15) &amp; POWER</span></div>
  <div class="fx-grid" id="fxPowerGrid"></div>
  <div id="fxList"></div>
</div>

<div class="card">
  <div class="sec"><span>31-BAND GRAPHIC EQ</span><button class="btn" style="flex:0 0 auto;padding:4px 10px;font-size:11px" onclick="toggleEq()">SHOW / HIDE</button></div>
  <div class="eq-grid" id="eqList" style="display:none"></div>
</div>

<script>
const TOKEN = "__TOKEN__";
const CH_NAMES = ["YOUTUBE","MIC","LINE IN"];
const CH_SHORT = ["YT","MIC","LINE"];
const CH_COLORS = ["#38bdf8","#34d399","#fbbf24"];
const FX_POWER_NAMES = ["GATE","COMP","REV","DLY","WIDTH","EXC","LIM"];
const PRESETS = [
  [2,"BASS BOOST"],[3,"VOCAL / SPEECH"],[4,"POP"],[5,"ROCK"],
  [6,"JAZZ"],[7,"CLASSICAL"],[8,"MOVIE / SURROUND"],[9,"KARAOKE"]
];
const FX = [
  ["NOISE GATE (dB)",-90,-20,1],["COMP THRESH (dB)",-60,0,0.5],["COMP RATIO",1,20,0.1],
  ["REVERB MIX",0,0.8,0.01],["DELAY MIX",0,0.8,0.01],["DELAY TIME (ms)",50,1000,1],
  ["STEREO WIDTH",0,2,0.01],["EXCITER",0,1,0.01],["LIMITER CEIL (dB)",-12,-0.1,0.1],
  ["REVERB SIZE",0.05,0.95,0.01],["DLY FEEDBACK",0,0.85,0.01],["DLY FILTER (Hz)",1000,12000,50],
  ["DLY DUCK",0,1,0.01],["REV PREDELAY (ms)",0,120,1],["REV DAMP",0.05,0.95,0.01]
];
const FREQS = ["20","25","31.5","40","50","63","80","100","125","160","200","250","315","400","500","630","800","1k","1.2k","1.6k","2k","2.5k","3.2k","4k","5k","6.3k","8k","10k","12.5k","16k","20k"];

let bypass = false;
let bcOn = false;
let subOn = false;
let agcOn = false;
let mbOn = false;
let ppOn = false;
let fxOn = [true,true,true,true,true,true,true];
let chMuted = [false,false,false];
let lastSend = {};
let draggingUntil = 0;

function initUI(){
  const mEl = document.getElementById("mixerList");
  CH_NAMES.forEach((name,i)=>{
    const d = document.createElement("div");
    d.className = "ch-box";
    d.innerHTML = `<div class="ch-hdr">
        <span class="ch-name" style="color:${CH_COLORS[i]}">${name}</span>
        <span class="sl-val" id="vCh${i}" style="color:${CH_COLORS[i]};margin-left:auto;margin-right:8px">0.0 dB</span>
        <button class="btn mute-btn" id="mCh${i}" onclick="toggleMute(${i})">M</button>
      </div>
      <input type="range" id="chvol${i}" min="-36" max="12" step="0.1" style="accent-color:${CH_COLORS[i]}" oninput="onSlider('chvol${i}',this.value)">`;
    mEl.appendChild(d);
  });

  const pEl = document.getElementById("presets");
  PRESETS.forEach(([id,name])=>{
    const b = document.createElement("button");
    b.className = "btn";
    b.id = "pr" + id;
    b.textContent = name;
    b.onclick = () => send("preset", id);
    pEl.appendChild(b);
  });

  const fpEl = document.getElementById("fxPowerGrid");
  FX_POWER_NAMES.forEach((name,i)=>{
    const b = document.createElement("button");
    b.className = "btn fx-on";
    b.id = "fxBtn" + i;
    b.textContent = name + ": ON";
    b.onclick = () => toggleFx(i);
    fpEl.appendChild(b);
  });
  const ppBtn = document.createElement("button");
  ppBtn.className = "btn";
  ppBtn.id = "btnPp";
  ppBtn.textContent = "P-PONG";
  ppBtn.onclick = () => togglePp();
  fpEl.appendChild(ppBtn);

  const fxEl = document.getElementById("fxList");
  FX.forEach(([name,min,max,step],i)=>{
    const d = document.createElement("div");
    d.className = "sl-row";
    d.innerHTML = `<div class="sl-top"><span>${name}</span><span class="sl-val" id="vFx${i}">0</span></div>
      <input type="range" id="fx${i}" min="${min}" max="${max}" step="${step}" oninput="onSlider('fx${i}',this.value)">`;
    fxEl.appendChild(d);
  });

  const eqEl = document.getElementById("eqList");
  FREQS.forEach((f,i)=>{
    const d = document.createElement("div");
    d.className = "eq-item";
    d.innerHTML = `<div class="eq-f">${f}</div>
      <input type="range" id="band${i}" min="-12" max="12" step="0.1" oninput="onSlider('band${i}',this.value)">
      <div class="eq-v" id="vBand${i}">0.0</div>`;
    eqEl.appendChild(d);
  });
}

function toggleEq(){
  const el = document.getElementById("eqList");
  el.style.display = (el.style.display === "none") ? "grid" : "none";
}

function fmt(k,v){
  const num = parseFloat(v);
  if(isNaN(num)) return "0";
  if(k==="master"||k==="outvol"||k.startsWith("chvol")||k==="agctarget"||k==="agcboost"||k.startsWith("mb")) return num.toFixed(1)+" dB";
  if(k==="subhz"||k==="hpf"||k==="lpf"||k==="bcfreq"||k==="fx11") return Math.round(num)+" Hz";
  if(k==="bcdb") return num.toFixed(1)+" dB";
  if(k==="bcq") return num.toFixed(2);
  if(k.startsWith("band")) return num.toFixed(1);
  if(k==="fx0"||k==="fx5"||k==="fx13") return Math.round(num).toString();
  if(k==="fx1"||k==="fx2"||k==="fx8") return num.toFixed(1);
  return num.toFixed(2);
}

function setVal(id, val, labelId, key){
  const el = document.getElementById(id);
  if(el && val !== undefined && val !== null) el.value = val;
  if(labelId){
    const lb = document.getElementById(labelId);
    if(lb && val !== undefined && val !== null) lb.textContent = fmt(key, val);
  }
}

function labelIdFor(k){
  if(k==="master") return "vMaster";
)HTML";
        html += R"HTML(  if(k==="outvol") return "vOutVol";
  if(k==="bcfreq") return "vBcFreq";
  if(k==="bcdb") return "vBcDb";
  if(k==="bcq") return "vBcQ";
  if(k==="subhz") return "vSubHz";
  if(k==="hpf") return "vHpf";
  if(k==="lpf") return "vLpf";
  if(k==="agctarget") return "vAgcTarget";
  if(k==="agcboost") return "vAgcBoost";
  if(k.startsWith("chvol")) return "vCh"+k.slice(5);
  if(k.startsWith("mb")) return "vMb"+k.slice(2);
  if(k.startsWith("fx")) return "vFx"+k.slice(2);
  if(k.startsWith("band")) return "vBand"+k.slice(4);
  return null;
}

function onSlider(k,v){
  draggingUntil = Date.now() + 700;
  const lid = labelIdFor(k);
  if(lid){
    const el = document.getElementById(lid);
    if(el) el.textContent = fmt(k,v);
  }
  const now = Date.now();
  if(lastSend[k] && now - lastSend[k] < 45) return;
  lastSend[k] = now;
  send(k, v, true);
}

function toggleBc(){ send("bcon", bcOn ? "0" : "1"); }
function toggleSub(){ send("subon", subOn ? "0" : "1"); }
function toggleBypass(){ send("bypass", bypass ? "0" : "1"); }
function toggleAgc(){ send("agc", agcOn ? "0" : "1"); }
function toggleMb(){ send("mb", mbOn ? "0" : "1"); }
function togglePp(){ send("pp", ppOn ? "0" : "1"); }
function toggleFx(i){ send("fxon"+i, fxOn[i] ? "0" : "1"); }
function toggleMute(i){ send("mute"+i, chMuted[i] ? "0" : "1"); }

function send(k,v,quiet){
  fetch(`/api/set?t=${encodeURIComponent(TOKEN)}&k=${encodeURIComponent(k)}&v=${encodeURIComponent(v)}`,{method:"POST"})
    .then(r=>{
      if(!r.ok) throw new Error("HTTP "+r.status);
      if(!quiet) setTimeout(poll,120);
    })
    .catch(()=>{
      document.getElementById("conn").textContent="OFFLINE";
      document.getElementById("conn").style.color="#fca5a5";
    });
}

function poll(){
  fetch(`/api/state?t=${encodeURIComponent(TOKEN)}`)
    .then(r=>{ if(!r.ok) throw new Error("HTTP "+r.status); return r.json(); })
    .then(s=>{
      document.getElementById("conn").textContent="CONNECTED";
      document.getElementById("conn").style.color="#86efac";
      document.getElementById("status").textContent = s.status || "READY";

      const vl = document.getElementById("vLufs");
      if(vl){
        const lufs = parseFloat(s.lufs);
        if(isNaN(lufs) || lufs <= -59) { vl.textContent = "-inf"; vl.style.color = "#38bdf8"; }
        else { vl.textContent = lufs.toFixed(1); vl.style.color = lufs > -10 ? "#f87171" : "#38bdf8"; }
      }
      const vgr = document.getElementById("vGr");
      if(vgr){
        const gr = parseFloat(s.grDb || 0);
        vgr.textContent = gr.toFixed(1) + " dB";
      }

      const ac = (typeof s.activeCh === "number") ? s.activeCh : (s.mode==="mic"?1:0);
      [0,1,2].forEach(i=>{
        const b = document.getElementById("chBtn"+i);
        if(b) b.className = "btn ch"+i + (ac===i?" active":"");
      });

      const at = document.getElementById("agcTitle");
      if(at) at.textContent = (CH_SHORT[ac]||"CH") + " LUFS AUTO / 3-BAND";

      bypass = !!s.bypass;
      const bb = document.getElementById("btnBypass");
      if(bb){ bb.textContent = bypass ? "BYPASS: ON" : "BYPASS: OFF"; bb.className = "btn" + (bypass ? " danger" : ""); }

      agcOn = !!s.agcOn;
      const ba = document.getElementById("btnAgc");
      if(ba){ ba.textContent = (CH_SHORT[ac]||"") + (agcOn ? " AGC: ON" : " AGC: OFF"); ba.className = "btn" + (agcOn ? " agc-on" : ""); }

      const vg = document.getElementById("vAgcGain");
      if(vg){
        const gdb = parseFloat(s.agcGainDb || 0);
        vg.textContent = (gdb >= 0 ? "+" : "") + gdb.toFixed(1) + " dB";
      }

      bcOn = !!s.bcOn;
      const bcCard = document.getElementById("bassCutCard");
      if(bcCard) bcCard.style.opacity = (ac === 1) ? "0.45" : "1";
      const bbc = document.getElementById("btnBc");
      if(bbc){
        bbc.disabled = (ac === 1);
        bbc.textContent = (ac === 1) ? "MIC: BASS CUT N/A" : ((CH_SHORT[ac]||"") + (bcOn ? " BASS CUT: ON" : " BASS CUT: OFF"));
        bbc.className = "btn" + ((ac !== 1 && bcOn) ? " agc-on" : "");
      }

      subOn = !!s.subOn;
      const bs = document.getElementById("btnSub");
      if(bs){ bs.textContent = subOn ? "SUBSONIC: ON" : "SUBSONIC: OFF"; bs.className = "btn" + (subOn ? " ch2 active" : ""); }

      mbOn = !!s.mbOn;
      const bm = document.getElementById("btnMb");
      if(bm){ bm.textContent = mbOn ? "3-BAND: ON" : "3-BAND: OFF"; bm.className = "btn" + (mbOn ? " active" : ""); }

      ppOn = !!s.pingPong;
      const bp = document.getElementById("btnPp");
      if(bp){ bp.textContent = ppOn ? "P-PONG: ON" : "P-PONG"; bp.className = "btn" + (ppOn ? " pp-on" : ""); }

      if(Array.isArray(s.fxOn)){
        s.fxOn.forEach((on,i)=>{
          fxOn[i] = !!on;
          const fb = document.getElementById("fxBtn"+i);
          if(fb){ fb.textContent = FX_POWER_NAMES[i] + (fxOn[i] ? ": ON" : ": OFF"); fb.className = "btn" + (fxOn[i] ? " fx-on" : ""); }
        });
      }

      if(Array.isArray(s.chMute)){
        s.chMute.forEach((m,i)=>{
          chMuted[i] = !!m;
          const mb = document.getElementById("mCh"+i);
          if(mb) mb.className = "btn mute-btn" + (chMuted[i] ? " danger" : "");
        });
      }

      PRESETS.forEach(([id])=>{
        const b = document.getElementById("pr"+id);
        if(b) b.className = "btn" + (s.preset===id?" active":"");
      });

      if(Date.now() < draggingUntil) return;

      setVal("master", s.master, "vMaster", "master");
      setVal("outvol", s.outVol, "vOutVol", "outvol");
      setVal("bcfreq", s.bcFreq, "vBcFreq", "bcfreq");
      setVal("bcdb", s.bcDb, "vBcDb", "bcdb");
      setVal("bcq", s.bcQ, "vBcQ", "bcq");
      setVal("subhz", s.subHz, "vSubHz", "subhz");
      setVal("hpf", s.hpf, "vHpf", "hpf");
      setVal("lpf", s.lpf, "vLpf", "lpf");
      setVal("agctarget", s.agcTarget, "vAgcTarget", "agctarget");
      setVal("agcboost", s.agcBoost, "vAgcBoost", "agcboost");

      if(Array.isArray(s.chVol)) s.chVol.forEach((v,i)=>setVal("chvol"+i, v, "vCh"+i, "chvol"+i));
      if(Array.isArray(s.mb)) s.mb.forEach((v,i)=>setVal("mb"+i, v, "vMb"+i, "mb"+i));
      if(Array.isArray(s.fx)) s.fx.forEach((v,i)=>setVal("fx"+i, v, "vFx"+i, "fx"+i));
      if(Array.isArray(s.bands)) s.bands.forEach((v,i)=>setVal("band"+i, v, "vBand"+i, "band"+i));
    })
    .catch(()=>{
      document.getElementById("conn").textContent="OFFLINE";
      document.getElementById("conn").style.color="#fca5a5";
    });
}

initUI();
poll();
setInterval(poll, 1000);
</script>
</body>
</html>)HTML";
        html = html.replace("__TOKEN__", token);
        return html;
    }

    Callbacks callbacks;
    juce::StreamingSocket listener;
    std::atomic<bool> running { false };
    juce::String localIp { "127.0.0.1" };
    int boundPort = 0;
    juce::String token;
    juce::String remoteUrl;
};

#endif // ROYAL_QR_ONLY_TEST
