// compile_shaders.c - compiles HLSL with Microsoft's d3dcompiler_47.dll, for tools/build_shaders.py
//
// Usage: compile_shaders.exe <d3dcompiler_47.dll> <list>
// Each line of the list (UTF-8) is one shader: source|entry point|profile|output, both files with their whole path. The
// output is the bytecode, without reflection and debug data. build_shaders.py builds this with MinGW-w64 and runs it
// under Wine. Wine has a d3dcompiler_47 of its own, which cannot compile all of WSMod's shaders and makes other code of
// the rest: given that one, this stops.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#define COBJMACROS
#include <windows.h>

#include <d3dcompiler.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/// The longest path and the longest line of the list, in characters.
enum { PATH_SIZE = 1024, LINE_SIZE = 4096 };

/// The most files one shader may include, each time counted.
enum { INCLUDES = 64 };

/// D3DCompileFromFile.
typedef HRESULT WINAPI CompileFromFile(LPCWSTR path, const D3D_SHADER_MACRO* defines, ID3DInclude* include,
                                       LPCSTR entry, LPCSTR profile, UINT flags, UINT effect_flags, ID3DBlob** code,
                                       ID3DBlob** messages);
/// D3DStripShader.
typedef HRESULT WINAPI StripShader(LPCVOID code, SIZE_T size, UINT flags, ID3DBlob** stripped);

/// A file the compiler has been given.
typedef struct {
    void* data;
    wchar_t folder[PATH_SIZE]; ///< Where it is, with the last backslash.
} Included;

static Included g_included[INCLUDES];
static size_t g_included_count;
static wchar_t g_source_folder[PATH_SIZE]; ///< Where the shader's own source is, with the last backslash.

/// Takes the file's name off a path.
///
/// @param path  The path; what follows its last backslash goes.
static void keep_folder(wchar_t* path) {
    wchar_t* last = wcsrchr(path, L'\\');
    if (last != nullptr) {
        last[1] = L'\0';
    }
}

/// Reads a whole file.
///
/// @param path  The file.
/// @param size  Receives its size in bytes.
/// @return Its bytes, to be freed, or nullptr.
static void* read_file(const wchar_t* path, UINT* size) {
    FILE* file = _wfopen(path, L"rb");
    if (file == nullptr) {
        return nullptr;
    }
    fseek(file, 0, SEEK_END);
    const long length = ftell(file);
    rewind(file);
    char* data = length >= 0 ? malloc((size_t)length + 1) : nullptr;
    if (data != nullptr && fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data);
        data = nullptr;
    }
    fclose(file);
    *size = data != nullptr ? (UINT)length : 0;
    return data;
}

/// ID3DInclude's Open: looks for the file beside the one that includes it. The DLL's own handler looks beside the
/// shader's source only, so it does not find what an included file includes.
///
/// @param self    Unused.
/// @param type    Unused: "" and <> are the same here.
/// @param name    The name as written in the #include.
/// @param parent  The data of the file it is in, or nullptr for the shader's source.
/// @param data    Receives the file's bytes.
/// @param size    Receives how many.
/// @return S_OK, or E_FAIL if it is not there.
static HRESULT STDMETHODCALLTYPE include_open(ID3DInclude* self, const D3D_INCLUDE_TYPE type, const LPCSTR name,
                                              const LPCVOID parent, LPCVOID* data, UINT* size) {
    (void)self;
    (void)type;
    const wchar_t* folder = g_source_folder;
    for (size_t index = 0; index < g_included_count; index++) {
        if (g_included[index].data == parent) {
            folder = g_included[index].folder;
        }
    }
    wchar_t wide_name[PATH_SIZE];
    if (g_included_count == INCLUDES || !MultiByteToWideChar(CP_UTF8, 0, name, -1, wide_name, PATH_SIZE)) {
        return E_FAIL;
    }
    Included* included = &g_included[g_included_count];
    if (wcslen(folder) + wcslen(wide_name) >= PATH_SIZE) {
        return E_FAIL;
    }
    wcscpy(included->folder, folder);
    wcscat(included->folder, wide_name);
    for (wchar_t* at = included->folder; *at != L'\0'; at++) {
        if (*at == L'/') {
            *at = L'\\';
        }
    }
    included->data = read_file(included->folder, size);
    if (included->data == nullptr) {
        return E_FAIL;
    }
    keep_folder(included->folder);
    g_included_count++;
    *data = included->data;
    return S_OK;
}

/// ID3DInclude's Close: nothing yet, since a file's data tells which folder it was in until the shader is compiled.
///
/// @param self  Unused.
/// @param data  Unused.
/// @return S_OK.
static HRESULT STDMETHODCALLTYPE include_close(ID3DInclude* self, const LPCVOID data) {
    (void)self;
    (void)data;
    return S_OK;
}

static ID3DIncludeVtbl g_include_methods = {.Open = include_open, .Close = include_close};
static ID3DInclude g_include = {.lpVtbl = &g_include_methods};

/// Compiles one shader and writes its bytecode. Prints the compiler's messages, warnings too.
///
/// @param compile  The DLL's D3DCompileFromFile.
/// @param strip    The DLL's D3DStripShader.
/// @param line     A line of the list, which is cut up.
/// @return Whether the output was written.
static bool compile_one(CompileFromFile* compile, StripShader* strip, char* line) {
    const char* source = strtok(line, "|\r\n");
    const char* entry = strtok(nullptr, "|\r\n");
    const char* profile = strtok(nullptr, "|\r\n");
    const char* output = strtok(nullptr, "|\r\n");
    wchar_t source_path[PATH_SIZE];
    wchar_t output_path[PATH_SIZE];
    if (output == nullptr || !MultiByteToWideChar(CP_UTF8, 0, source, -1, source_path, PATH_SIZE) ||
        !MultiByteToWideChar(CP_UTF8, 0, output, -1, output_path, PATH_SIZE)) {
        printf("a line of the list cannot be read\n");
        return false;
    }
    wcscpy(g_source_folder, source_path);
    keep_folder(g_source_folder);

    ID3DBlob* code = nullptr;
    ID3DBlob* messages = nullptr;
    ID3DBlob* stripped = nullptr;
    HRESULT result = compile(source_path, nullptr, &g_include, entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code,
                             &messages);
    if (messages != nullptr) {
        printf("%s: %s\n", entry, (const char*)ID3D10Blob_GetBufferPointer(messages));
        ID3D10Blob_Release(messages);
    }
    if (SUCCEEDED(result)) {
        result = strip(ID3D10Blob_GetBufferPointer(code), ID3D10Blob_GetBufferSize(code),
                       D3DCOMPILER_STRIP_REFLECTION_DATA | D3DCOMPILER_STRIP_DEBUG_INFO, &stripped);
        ID3D10Blob_Release(code);
    }
    while (g_included_count > 0) {
        g_included_count--;
        free(g_included[g_included_count].data);
    }
    if (FAILED(result)) {
        printf("%s, %s: failed (0x%08lx)\n", source, entry, (unsigned long)result);
        return false;
    }

    const size_t size = ID3D10Blob_GetBufferSize(stripped);
    FILE* file = _wfopen(output_path, L"wb");
    bool written = file != nullptr && fwrite(ID3D10Blob_GetBufferPointer(stripped), 1, size, file) == size;
    if (file != nullptr && fclose(file) != 0) {
        written = false;
    }
    ID3D10Blob_Release(stripped);
    if (!written) {
        printf("%s: cannot be written\n", output);
    }
    return written;
}

/// Loads the compiler and compiles each shader of the list.
///
/// @param count      How many arguments there are, the program's name counted.
/// @param arguments  The program's name, the DLL, the list.
/// @return 0 if every shader was compiled, else 1.
int wmain(const int count, wchar_t** arguments) {
    if (count != 3) {
        printf("usage: compile_shaders.exe <d3dcompiler_47.dll> <list>\n");
        return 1;
    }
    const HMODULE compiler = LoadLibraryW(arguments[1]);
    if (compiler == nullptr) {
        printf("the compiler cannot be loaded (error %lu): it must be Microsoft's 64-bit DLL, not Wine's own\n",
               GetLastError());
        return 1;
    }
    // Wine writes this after the DOS header of the DLLs it makes itself
    static const char WINE_MARK[] = "Wine builtin";
    if (memcmp((const char*)compiler + sizeof(IMAGE_DOS_HEADER), WINE_MARK, sizeof WINE_MARK - 1) == 0) {
        printf("this is Wine's own d3dcompiler_47.dll: Microsoft's is needed\n");
        return 1;
    }
    CompileFromFile* compile = (CompileFromFile*)(void*)GetProcAddress(compiler, "D3DCompileFromFile");
    StripShader* strip = (StripShader*)(void*)GetProcAddress(compiler, "D3DStripShader");
    if (compile == nullptr || strip == nullptr) {
        printf("this is not a d3dcompiler_47.dll\n");
        return 1;
    }
    FILE* list = _wfopen(arguments[2], L"rb");
    if (list == nullptr) {
        printf("the list cannot be read\n");
        return 1;
    }
    bool all = true;
    char line[LINE_SIZE];
    while (fgets(line, sizeof line, list) != nullptr) {
        all = compile_one(compile, strip, line) && all;
    }
    fclose(list);
    return all ? 0 : 1;
}
