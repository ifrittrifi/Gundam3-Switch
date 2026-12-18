// Dump the decrypted/decompressed XEX image and section table (read-only on input).
// Build: see scripts/build_xex_dump.sh   Usage: xex_dump default.xex out.bin
#include <cstdio>
#include <vector>
#include <fstream>
#include <iterator>
#include <image.h>
int main(int argc, char** argv) {
    if (argc < 3) { puts("usage: xex_dump in.xex out.bin"); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
    Image im = Image::ParseImage(d.data(), d.size());
    printf("base=0x%zX size=0x%X entry=0x%zX\n", im.base, im.size, im.entry_point);
    for (auto& s : im.sections)
        printf("section %-10s base=0x%zX size=0x%X flags=0x%X\n", s.name.c_str(), s.base, s.size, s.flags);
    FILE* o = fopen(argv[2], "wb");
    fwrite(im.data.get(), 1, im.size, o);
    fclose(o);
}
