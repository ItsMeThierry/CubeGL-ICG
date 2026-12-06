## Pré-requisitos e Preparação

Antes de compilar, certifique-se de que a pasta **`third_party`** exista na raiz do projeto com os seguintes arquivos:

- **FastNoiseLite:** `third_party/FastNoiseLite/FastNoiseLite.h`
- **glad:** gere em [glad.dav1d.de](https://glad.dav1d.de/) (`C/C++`, `OpenGL 3.3+`, `Core`, com *Generate a loader* marcado) e extraia as pastas `include/` e `src/` em `third_party/glad/` (contendo `src/glad.c` e `include/glad/glad.h`)
- **stb:** `third_party/stb/stb_image.h` e `third_party/stb/stb_easy_font.h`

> **Nota:** Certifique-se também de que a pasta **`biomas/`** exista na raiz do projeto (mesmo vazia), pois o CMake a copia automaticamente para `build/` ao final da compilação.

---

## Para rodar (LINUX)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j && ./build/projeto_icg
```

---

## Para rodar (WINDOWS)

Requer **MSYS2 (MinGW 64-bit)** com `C:\msys64\mingw64\bin` no `Path` do sistema e os pacotes `gcc`, `cmake` e `ninja` instalados:

```bash
pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja
```

### Atalho para baixar `FastNoiseLite` e `stb` (PowerShell na raiz do projeto)

```powershell
mkdir third_party\glad, third_party\FastNoiseLite, third_party\stb, biomas
curl.exe -L -o third_party\FastNoiseLite\FastNoiseLite.h [https://raw.githubusercontent.com/Auburn/FastNoiseLite/master/Cpp/FastNoiseLite.h](https://raw.githubusercontent.com/Auburn/FastNoiseLite/master/Cpp/FastNoiseLite.h)
curl.exe -L -o third_party\stb\stb_image.h [https://raw.githubusercontent.com/nothings/stb/master/stb_image.h](https://raw.githubusercontent.com/nothings/stb/master/stb_image.h)
curl.exe -L -o third_party\stb\stb_easy_font.h [https://raw.githubusercontent.com/nothings/stb/master/stb_easy_font.h](https://raw.githubusercontent.com/nothings/stb/master/stb_easy_font.h)
```

*(Depois, basta extrair o `glad` gerado para dentro de `third_party\glad\`.)*

### Compilar e executar (PowerShell na raiz do projeto)

```powershell
cmake -S . -B build -G "Ninja" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
.\build\projeto_icg.exe
```
