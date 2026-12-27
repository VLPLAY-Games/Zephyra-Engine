#include <numeric>
// Composite flat RGBA layers in file order. Linked cels share their decoded pixels.
static void aseprite(const std::string &name, const std::string &dir, int limit, const std::string &mode) {
    using namespace std;
    ifstream input(name, ios::binary);
    string data((istreambuf_iterator<char>(input)), {});
    auto get = [&](size_t at, int n = 2) {
        unsigned v = 0;
        while (n)
            v = v * 256 + (unsigned char)data.at(at + --n);
        return v;
    };
    int count = get(6), w = get(8), h = get(10);
    require(data.size() >= 128 && get(0, 4) == data.size() && get(4) == 0xa5e0 && get(12) == 32 && w && h &&
                w <= 8192 && h <= 8192 && count && count <= 256,
            "Invalid Aseprite RGBA header");
    struct Image {
        int w, h;
        vector<unsigned char> pixels;
    };
    struct Cel {
        int x, y, opacity;
        shared_ptr<Image> image;
    };
    map<pair<int, int>, shared_ptr<Image>> images;
    vector<int> layers, durations;
    vector<string> files;
    size_t pos = 128, total = 0;
    int tick = 0;
    for (int frame = 0; frame < count; frame++) {
        auto end = pos + get(pos, 4);
        int duration = get(pos + 8);
        require(duration && get(pos + 4) == 0xf1fa && end >= pos + 16 && end <= data.size(), "Invalid frame");
        tick = gcd(tick, duration);
        durations.push_back(duration);
        auto chunks = get(pos + 12, 4);
        if (!chunks)
            chunks = get(pos + 6);
        pos += 16;
        map<int, Cel> cels;
        while (chunks--) {
            auto size = get(pos, 4), type = get(pos + 4);
            require(size >= 6 && pos + size <= end, "Truncated chunk");
            auto p = pos + 6;
            pos += size;
            if (type == 0x2004) {
                require(size >= 19 && !get(p + 2) && !get(p + 4) && !get(p + 10),
                        "Only flat normal-blend layers supported");
                layers.push_back((get(p) & 1) ? ((get(14, 4) & 1) ? get(p + 12, 1) : 255) : 0);
            } else if (type == 0x2005) {
                int layer = get(p), kind = get(p + 7);
                require(size >= 24 && size_t(layer) < layers.size() && !get(p + 9), "Invalid cel");
                auto &image = images[{frame, layer}];
                if (kind == 1)
                    image = images.at({int(get(p + 16)), layer});
                else {
                    require((kind == 0 || kind == 2) && size >= 26, "Unsupported cel");
                    image = make_shared<Image>();
                    int a = image->w = get(p + 16), b = image->h = get(p + 18);
                    require(a > 0 && a <= 8192 && b > 0 && b <= 8192 &&
                                (total += size_t(a) * b * 4) <= 512 * 1024 * 1024,
                            "Cel exceeds memory limit");
                    int bytes = a * b * 4;
                    image->pixels.resize(bytes);
                    char *dst = (char *)image->pixels.data();
                    if (kind == 2)
                        require(stbi_zlib_decode_buffer(dst, bytes, data.data() + p + 20, size - 26) == bytes,
                                "Bad compressed cel");
                    else {
                        require(size == unsigned(bytes + 26), "Bad cel length");
                        memcpy(dst, data.data() + p + 20, bytes);
                    }
                }
                require(bool(image), "Invalid linked cel");
                cels[layer] = {int16_t(get(p + 2)), int16_t(get(p + 4)), int(get(p + 6, 1)), image};
            } else
                require(type == 4 || type == 17 || type == 0x2007 || type == 0x2008 || type == 0x2018 ||
                            type == 0x2019 || type == 0x2020 || type == 0x2022 || type == 0x2023,
                        "Unsupported Aseprite chunk");
        }
        pos = end;
        vector<unsigned char> pixels(size_t(w) * h * 4);
        for (auto &[layer, c] : cels) {
            auto &img = *c.image;
            if (!layers[layer])
                continue;
            for (int y = max(0, -c.y); y < min(h - c.y, img.h); y++)
                for (int x = max(0, -c.x); x < min(w - c.x, img.w); x++) {
                    auto src = &img.pixels[(y * img.w + x) * 4], dst = &pixels[((y + c.y) * w + x + c.x) * 4];
                    double a = src[3] * c.opacity * layers[layer] / 16581375., b = dst[3] * (1 - a) / 255.;
                    if (a + b)
                        for (int k = 0; k < 3; k++)
                            dst[k] = lround((a * src[k] + b * dst[k]) / (a + b));
                    dst[3] = lround((a + b) * 255);
                }
        }
        auto raw = dir + "raw.png", file = dir + "frame" + to_string(frame) + ".png";
        require(stbi_write_png(raw.c_str(), w, h, 4, pixels.data(), w * 4), "Cannot write frame");
        texture(raw.c_str(), file.c_str(), limit, mode, false);
        fs::remove(raw);
        files.push_back(file);
    }
    require(pos == data.size(), "Trailing Aseprite bytes");
    vector<char *> args;
    for (auto &file : files)
        args.push_back(file.data());
    sheet((dir + "sheet.png").c_str(), count, args.data());
    ofstream out(dir + "clip.zanim");
    int columns = int(ceil(sqrt(double(count))));
    out << "ZANIM 1\ntexture \"" << name << ".sheet.png\"\ngrid " << columns << " "
        << (count + columns - 1) / columns << "\nfps " << 1000. / tick << "\nloop 1\nframes";
    int expanded = 0;
    for (int i = 0; i < count; i++)
        for (int k = 0; k < durations[i] / tick; k++) {
            require(++expanded <= 256, "Too many animation frames");
            out << " " << i;
        }
    out << "\n";
    out.close();
    require(bool(out), "Cannot write animation");
}
