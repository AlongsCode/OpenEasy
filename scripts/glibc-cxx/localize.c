// Convert GNU unique bindings so objcopy can localize the private C++ runtime.
#include <elf.h>
#include <stdio.h>
int main(int argc, char** argv) {
    if (argc < 2) return 1;
    FILE* f = fopen(argv[1], "r+b");
    if (!f) return 2;
    Elf64_Ehdr eh;
    if (fread(&eh, sizeof(eh), 1, f) != 1) return 3;
    for (int i = 0; i < eh.e_shnum; ++i) {
        Elf64_Shdr sh;
        fseek(f, (long)(eh.e_shoff + (Elf64_Off)i * eh.e_shentsize), SEEK_SET);
        if (fread(&sh, sizeof(sh), 1, f) != 1) return 4;
        if (sh.sh_type == SHT_SYMTAB) {
            size_t n = sh.sh_size / sh.sh_entsize;
            for (size_t j = 0; j < n; ++j) {
                Elf64_Sym sym;
                long pos = (long)(sh.sh_offset + j * sh.sh_entsize);
                fseek(f, pos, SEEK_SET);
                if (fread(&sym, sizeof(sym), 1, f) != 1) return 5;
                if (ELF64_ST_BIND(sym.st_info) == STB_GNU_UNIQUE) {
                    sym.st_info = ELF64_ST_INFO(STB_WEAK, ELF64_ST_TYPE(sym.st_info));
                    fseek(f, pos, SEEK_SET);
                    if (fwrite(&sym, sizeof(sym), 1, f) != 1) return 6;
                }
            }
        }
    }
    fclose(f);
    return 0;
}
