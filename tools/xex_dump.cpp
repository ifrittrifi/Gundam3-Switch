// Dump the decrypted/decompressed XEX image, section table and import list (read-only on input).
// Build: scripts/build_xex_dump.sh (needs the Gundam3 XenonRecomp patch).
// Usage: xex_dump default.xex out.bin [imports.tsv]
#include <cstdio>
#include <vector>
#include <fstream>
#include <iterator>
#include <image.h>
int main(int argc, char** argv) {
    if (argc < 3) { puts("usage: xex_dump in.xex out.bin [imports.tsv]"); return 1; }
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
    Image im = Image::ParseImage(d.data(), d.size());
    printf("base=0x%zX size=0x%X entry=0x%zX\n", im.base, im.size, im.entry_point);
    for (auto& s : im.sections)
        printf("section %-10s base=0x%zX size=0x%X flags=0x%X\n", s.name.c_str(), s.base, s.size, s.flags);
    FILE* o = fopen(argv[2], "wb");
    fwrite(im.data.get(), 1, im.size, o);
    fclose(o);
    if (argc > 3) {
        FILE* t = fopen(argv[3], "w");
        fprintf(t, "library\tordinal\tthunk\ttype\tname\n");
        for (auto& r : im.imports)
            fprintf(t, "%s\t%u\t0x%X\t%u\t%s\n", r.library.c_str(), r.ordinal, r.address, r.type, r.name.c_str());
        fclose(t);
    }
}
