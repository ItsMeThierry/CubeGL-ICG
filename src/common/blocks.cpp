#include "blocks.h"

#include <nlohmann/json.hpp>
#include "stb_image.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

std::array<BlockInfo, block_id::MAX_BLOCKS> g_blocks;
std::unordered_map<std::string, BlockID>    g_name_to_id;
std::array<BlockID, 10>                     g_key_to_block{}; // indices 1..9
std::vector<TextureLayerInfo>               g_texture_layers;
bool                                        g_init = false;

void report_error(const std::string& file, const std::string& field, const std::string& msg) {
    if (field.empty()) {
        std::fprintf(stderr, "[blocos] Erro em '%s': %s\n", file.c_str(), msg.c_str());
    } else {
        std::fprintf(stderr, "[blocos] Erro em '%s' (campo '%s'): %s\n",
                     file.c_str(), field.c_str(), msg.c_str());
    }
}

bool is_valid_internal_name(const std::string& s) {
    if (s.empty()) return false;
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') continue;
        return false;
    }
    return true;
}

bool is_png_file(const std::string& rel) {
    if (rel.size() < 4) return false;
    std::string ext = rel.substr(rel.size() - 4);
    for (char& c : ext) c = (char)std::tolower((unsigned char)c);
    return ext == ".png";
}

struct PendingTex {
    bool        use_todas = false;
    std::string todas;
    std::string topo;
    std::string lado;
    std::string base;
};

struct LoadedBlock {
    BlockInfo   info;
    PendingTex  tex;
    std::string filePath;
};

bool parse_block_file(const fs::path& path, LoadedBlock& out) {
    const std::string file_str = path.string();
    const std::string stem = path.stem().string();

    if (!is_valid_internal_name(stem)) {
        report_error(file_str, "",
            "nome de arquivo invalido (use apenas letras minusculas, digitos e '_')");
        return false;
    }

    std::ifstream f(path);
    if (!f) {
        report_error(file_str, "", "nao foi possivel abrir o arquivo");
        return false;
    }

    json j;
    try {
        f >> j;
    } catch (const std::exception& e) {
        report_error(file_str, "", std::string("JSON invalido: ") + e.what());
        return false;
    }

    if (!j.is_object()) {
        report_error(file_str, "", "raiz do JSON deve ser um objeto");
        return false;
    }

    // id (obrigatorio, inteiro 0..255)
    if (!j.contains("id")) {
        report_error(file_str, "id", "campo obrigatorio ausente");
        return false;
    }
    if (!j["id"].is_number_integer()) {
        report_error(file_str, "id", "deve ser um inteiro");
        return false;
    }
    long long raw_id = j["id"].get<long long>();
    if (raw_id < 0 || raw_id > 255) {
        report_error(file_str, "id", "deve estar entre 0 e 255");
        return false;
    }

    BlockInfo& b = out.info;
    b.id           = (BlockID)raw_id;
    b.registered   = true;
    b.internalName = stem;
    b.name         = stem;
    out.filePath   = file_str;

    // nome (opcional)
    if (j.contains("nome")) {
        if (!j["nome"].is_string()) {
            report_error(file_str, "nome", "deve ser uma string");
            return false;
        }
        b.name = j["nome"].get<std::string>();
    }

    // modelo (opcional, padrao "cubo")
    if (j.contains("modelo")) {
        if (!j["modelo"].is_string()) {
            report_error(file_str, "modelo", "deve ser uma string");
            return false;
        }
        const std::string m = j["modelo"].get<std::string>();
        if (m == "cubo")        b.modelo = BlockModel::Cubo;
        else if (m == "cruz")   b.modelo = BlockModel::Cruz;
        else if (m == "nenhum") b.modelo = BlockModel::Nenhum;
        else {
            report_error(file_str, "modelo",
                "valor desconhecido '" + m + "' (esperado: cubo, cruz ou nenhum)");
            return false;
        }
    }

    if (b.modelo == BlockModel::Nenhum && b.internalName != "ar") {
        report_error(file_str, "modelo", "'nenhum' so e permitido para o bloco 'ar'");
        return false;
    }
    if (b.internalName == "ar" && b.modelo != BlockModel::Nenhum) {
        report_error(file_str, "modelo", "o bloco 'ar' deve usar modelo 'nenhum'");
        return false;
    }

    // opaco (opcional, padrao false)
    if (j.contains("opaco")) {
        if (!j["opaco"].is_boolean()) {
            report_error(file_str, "opaco", "deve ser booleano");
            return false;
        }
        b.opaco = j["opaco"].get<bool>();
    }

    // transparencia (opcional, padrao "nenhuma")
    if (j.contains("transparencia")) {
        if (!j["transparencia"].is_string()) {
            report_error(file_str, "transparencia", "deve ser uma string");
            return false;
        }
        const std::string t = j["transparencia"].get<std::string>();
        if (t == "nenhuma")          b.transparencia = BlockTransparency::Nenhuma;
        else if (t == "recortada")   b.transparencia = BlockTransparency::Recortada;
        else if (t == "translucida") b.transparencia = BlockTransparency::Translucida;
        else {
            report_error(file_str, "transparencia",
                "valor desconhecido '" + t + "' (esperado: nenhuma, recortada ou translucida)");
            return false;
        }
    }

    if (b.opaco && b.transparencia != BlockTransparency::Nenhuma) {
        report_error(file_str, "transparencia",
            "blocos com 'opaco: true' devem ter transparencia 'nenhuma'");
        return false;
    }

    // projeta_sombra (padrao = opaco)
    b.projetaSombra = b.opaco;
    if (j.contains("projeta_sombra")) {
        if (!j["projeta_sombra"].is_boolean()) {
            report_error(file_str, "projeta_sombra", "deve ser booleano");
            return false;
        }
        b.projetaSombra = j["projeta_sombra"].get<bool>();
    }

    // culla_iguais
    if (j.contains("culla_iguais")) {
        if (!j["culla_iguais"].is_boolean()) {
            report_error(file_str, "culla_iguais", "deve ser booleano");
            return false;
        }
        b.cullaIguais = j["culla_iguais"].get<bool>();
    }

    // substituivel
    if (j.contains("substituivel")) {
        if (!j["substituivel"].is_boolean()) {
            report_error(file_str, "substituivel", "deve ser booleano");
            return false;
        }
        b.substituivel = j["substituivel"].get<bool>();
    }

    // submerso
    if (j.contains("submerso")) {
        if (!j["submerso"].is_boolean()) {
            report_error(file_str, "submerso", "deve ser booleano");
            return false;
        }
        b.submerso = j["submerso"].get<bool>();
    }

    // ao_quebrar (padrao "ar")
    if (j.contains("ao_quebrar")) {
        if (!j["ao_quebrar"].is_string()) {
            report_error(file_str, "ao_quebrar", "deve ser uma string");
            return false;
        }
        b.aoQuebrarName = j["ao_quebrar"].get<std::string>();
    }

    // colocavel & tecla
    if (j.contains("colocavel")) {
        if (!j["colocavel"].is_boolean()) {
            report_error(file_str, "colocavel", "deve ser booleano");
            return false;
        }
        b.colocavel = j["colocavel"].get<bool>();
    }

    if (j.contains("tecla")) {
        if (!j["tecla"].is_number_integer()) {
            report_error(file_str, "tecla", "deve ser um inteiro entre 1 e 9");
            return false;
        }
        long long k = j["tecla"].get<long long>();
        if (k < 1 || k > 9) {
            report_error(file_str, "tecla", "deve estar entre 1 e 9");
            return false;
        }
        b.tecla = (int)k;
    }

    if (b.colocavel && b.tecla == 0) {
        report_error(file_str, "tecla", "obrigatoria para blocos com 'colocavel: true'");
        return false;
    }

    // luz
    if (j.contains("luz")) {
        if (!j["luz"].is_object()) {
            report_error(file_str, "luz", "deve ser um objeto { \"cor\": [r, g, b] }");
            return false;
        }
        const json& lz = j["luz"];
        if (!lz.contains("cor") || !lz["cor"].is_array() || lz["cor"].size() != 3) {
            report_error(file_str, "luz.cor", "deve ser um array de 3 numeros [r, g, b]");
            return false;
        }
        for (int i = 0; i < 3; ++i) {
            if (!lz["cor"][i].is_number()) {
                report_error(file_str, "luz.cor", "componentes RGB devem ser numeros");
                return false;
            }
            float v = lz["cor"][i].get<float>();
            if (v < 0.0f || v > 1.0f) {
                report_error(file_str, "luz.cor", "componentes RGB devem estar entre 0 e 1");
                return false;
            }
        }
        b.hasLight = true;
        b.lightR = lz["cor"][0].get<float>();
        b.lightG = lz["cor"][1].get<float>();
        b.lightB = lz["cor"][2].get<float>();
    }

    // emissao
    if (j.contains("emissao")) {
        if (!j["emissao"].is_number()) {
            report_error(file_str, "emissao", "deve ser um numero entre 0 e 1");
            return false;
        }
        b.emissao = j["emissao"].get<float>();
        if (b.emissao < 0.0f || b.emissao > 1.0f) {
            report_error(file_str, "emissao", "deve estar entre 0 e 1");
            return false;
        }
    }

    // Campos derivados
    b.ocluiVizinhos = b.opaco && (b.modelo == BlockModel::Cubo);
    b.bloqueiaCeu   = b.opaco;

    // texturas (obrigatorio exceto modelo == nenhum)
    if (b.modelo != BlockModel::Nenhum) {
        if (!j.contains("texturas") || !j["texturas"].is_object()) {
            report_error(file_str, "texturas", "campo obrigatorio (objeto) ausente");
            return false;
        }
        const json& tx = j["texturas"];
        if (tx.contains("todas")) {
            if (tx.size() != 1 || !tx["todas"].is_string()) {
                report_error(file_str, "texturas",
                    "'todas' deve ser uma string e nao pode ser combinada com outras chaves");
                return false;
            }
            out.tex.use_todas = true;
            out.tex.todas = tx["todas"].get<std::string>();
            if (!is_png_file(out.tex.todas)) {
                report_error(file_str, "texturas.todas", "caminho deve terminar com .png");
                return false;
            }
        } else {
            if (b.modelo == BlockModel::Cruz) {
                report_error(file_str, "texturas", "modelo 'cruz' aceita apenas a chave 'todas'");
                return false;
            }
            if (!tx.contains("topo") || !tx.contains("lado") || !tx.contains("base") ||
                tx.size() != 3 ||
                !tx["topo"].is_string() || !tx["lado"].is_string() || !tx["base"].is_string()) {
                report_error(file_str, "texturas",
                    "deve conter { \"todas\": ... } ou { \"topo\": ..., \"lado\": ..., \"base\": ... }");
                return false;
            }
            out.tex.use_todas = false;
            out.tex.topo = tx["topo"].get<std::string>();
            out.tex.lado = tx["lado"].get<std::string>();
            out.tex.base = tx["base"].get<std::string>();
            if (!is_png_file(out.tex.topo) || !is_png_file(out.tex.lado) || !is_png_file(out.tex.base)) {
                report_error(file_str, "texturas", "caminhos de textura devem terminar com .png");
                return false;
            }
        }
    }

    return true;
}

bool register_texture_slot(const std::string& rel_path,
                           const std::string& block_file,
                           const std::string& field_name,
                           float emissao,
                           const fs::path& textures_root,
                           int texels_per_block,
                           std::unordered_map<std::string, std::uint8_t>& tex_map,
                           std::uint8_t& out_layer) {
    auto it = tex_map.find(rel_path);
    if (it != tex_map.end()) {
        const float existing_em = g_texture_layers[it->second].emissao;
        if (std::fabs(existing_em - emissao) > 1e-4f) {
            report_error(block_file, "emissao",
                "textura '" + rel_path + "' usada por blocos com valores diferentes de emissao");
            return false;
        }
        out_layer = it->second;
        return true;
    }

    if ((int)g_texture_layers.size() >= block_id::MAX_TEXTURES) {
        report_error(block_file, field_name,
            "limite maximo de 256 texturas distintas excedido");
        return false;
    }

    fs::path full = textures_root / fs::path(rel_path);
    if (!fs::exists(full) || !fs::is_regular_file(full)) {
        report_error(block_file, field_name,
            "arquivo de textura nao encontrado: '" + full.string() + "'");
        return false;
    }

    int w = 0, h = 0, ch = 0;
    if (!stbi_info(full.string().c_str(), &w, &h, &ch)) {
        report_error(block_file, field_name,
            "arquivo de textura invalido ou corrompido: '" + full.string() + "'");
        return false;
    }
    if (w != texels_per_block || h != texels_per_block) {
        char buf[128];
        std::snprintf(buf, sizeof(buf),
            "textura '%s' tem dimensao %dx%d (esperado %dx%d)",
            full.string().c_str(), w, h, texels_per_block, texels_per_block);
        report_error(block_file, field_name, buf);
        return false;
    }

    std::uint8_t layer = (std::uint8_t)g_texture_layers.size();
    g_texture_layers.push_back(TextureLayerInfo{
        rel_path,
        full.string(),
        emissao
    });
    tex_map.emplace(rel_path, layer);
    out_layer = layer;
    return true;
}

} // namespace

bool blocks_init(const std::string& blocks_dir,
                 const std::string& textures_dir,
                 int texels_per_block,
                 bool require_ice) {
    if (g_init) return true;

    g_blocks.fill(BlockInfo{});
    g_name_to_id.clear();
    g_key_to_block.fill(block_id::AR);
    g_texture_layers.clear();

    const fs::path bdir(blocks_dir);
    if (!fs::exists(bdir) || !fs::is_directory(bdir)) {
        report_error(blocks_dir, "", "pasta de blocos nao encontrada");
        return false;
    }

    std::vector<fs::path> json_files;
    for (const auto& entry : fs::directory_iterator(bdir)) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().extension() == ".json") {
            json_files.push_back(entry.path());
        }
    }
    std::sort(json_files.begin(), json_files.end());

    if (json_files.empty()) {
        report_error(blocks_dir, "", "nenhum arquivo .json encontrado");
        return false;
    }

    std::array<bool, block_id::MAX_BLOCKS> id_used{};
    std::array<std::string, block_id::MAX_BLOCKS> id_file;
    std::array<int, 10> key_used{};
    std::array<std::string, 10> key_file;

    std::vector<LoadedBlock> loaded;
    loaded.reserve(json_files.size());

    for (const auto& p : json_files) {
        LoadedBlock lb;
        if (!parse_block_file(p, lb)) return false;

        const BlockID id = lb.info.id;
        if (id_used[id]) {
            report_error(lb.filePath, "id",
                "ID " + std::to_string((int)id) + " repetido (ja usado por '" + id_file[id] + "')");
            return false;
        }
        id_used[id] = true;
        id_file[id] = lb.filePath;

        if (lb.info.colocavel && lb.info.tecla >= 1 && lb.info.tecla <= 9) {
            const int k = lb.info.tecla;
            if (key_used[k]) {
                report_error(lb.filePath, "tecla",
                    "tecla " + std::to_string(k) + " repetida (ja usada por '" + key_file[k] + "')");
                return false;
            }
            key_used[k] = 1;
            key_file[k] = lb.filePath;
        }

        g_name_to_id[lb.info.internalName] = id;
        loaded.push_back(std::move(lb));
    }

    // Blocos obrigatorios
    auto it_ar = g_name_to_id.find("ar");
    if (it_ar == g_name_to_id.end() || it_ar->second != block_id::AR) {
        report_error(blocks_dir, "ar", "bloco 'ar' com id 0 e obrigatorio");
        return false;
    }
    if (g_name_to_id.find("pedra") == g_name_to_id.end()) {
        report_error(blocks_dir, "pedra", "bloco 'pedra' e obrigatorio");
        return false;
    }
    if (g_name_to_id.find("agua") == g_name_to_id.end()) {
        report_error(blocks_dir, "agua", "bloco 'agua' e obrigatorio");
        return false;
    }
    if (require_ice && g_name_to_id.find("gelo") == g_name_to_id.end()) {
        report_error(blocks_dir, "gelo", "bloco 'gelo' e obrigatorio quando algum bioma usa 'congela_agua'");
        return false;
    }

    // Ordenar por ID para atribuicao deterministica de camadas de textura (secao 5.3)
    std::sort(loaded.begin(), loaded.end(),
              [](const LoadedBlock& a, const LoadedBlock& b) {
                  return a.info.id < b.info.id;
              });

    const fs::path tdir(textures_dir);
    std::unordered_map<std::string, std::uint8_t> tex_map;

    for (auto& lb : loaded) {
        BlockInfo& b = lb.info;

        // Resolver ao_quebrar
        auto it_br = g_name_to_id.find(b.aoQuebrarName);
        if (it_br == g_name_to_id.end()) {
            report_error(lb.filePath, "ao_quebrar",
                "bloco inexistente '" + b.aoQuebrarName + "'");
            return false;
        }
        b.aoQuebrar = it_br->second;

        // Registrar texturas e atribuir camadas
        if (b.modelo != BlockModel::Nenhum) {
            if (lb.tex.use_todas) {
                std::uint8_t layer = 0;
                if (!register_texture_slot(lb.tex.todas, lb.filePath, "texturas.todas",
                                           b.emissao, tdir, texels_per_block, tex_map, layer)) {
                    return false;
                }
                b.texTop = b.texBottom = b.texEast = b.texWest = b.texSouth = b.texNorth = b.texUnique = layer;
            } else {
                std::uint8_t l_top = 0, l_lado = 0, l_base = 0;
                if (!register_texture_slot(lb.tex.topo, lb.filePath, "texturas.topo",
                                           b.emissao, tdir, texels_per_block, tex_map, l_top)) {
                    return false;
                }
                if (!register_texture_slot(lb.tex.lado, lb.filePath, "texturas.lado",
                                           b.emissao, tdir, texels_per_block, tex_map, l_lado)) {
                    return false;
                }
                if (!register_texture_slot(lb.tex.base, lb.filePath, "texturas.base",
                                           b.emissao, tdir, texels_per_block, tex_map, l_base)) {
                    return false;
                }
                b.texTop    = l_top;
                b.texBottom = l_base;
                b.texEast   = l_lado;
                b.texWest   = l_lado;
                b.texSouth  = l_lado;
                b.texNorth  = l_lado;
                b.texUnique = l_top;
            }
        }

        if (b.colocavel && b.tecla >= 1 && b.tecla <= 9) {
            g_key_to_block[b.tecla] = b.id;
        }
        g_blocks[b.id] = std::move(b);
    }

    g_init = true;
    return true;
}

const BlockInfo& block_info(BlockID id) {
    if (!g_blocks[id].registered) return g_blocks[block_id::AR];
    return g_blocks[id];
}

bool block_exists(BlockID id) {
    return g_blocks[id].registered;
}

bool block_find_id(const std::string& internal_name, BlockID& out_id) {
    auto it = g_name_to_id.find(internal_name);
    if (it == g_name_to_id.end()) return false;
    out_id = it->second;
    return true;
}

BlockID block_id_or(const std::string& internal_name, BlockID fallback) {
    auto it = g_name_to_id.find(internal_name);
    return (it == g_name_to_id.end()) ? fallback : it->second;
}

BlockID block_for_key(int key) {
    if (key < 1 || key > 9) return block_id::AR;
    return g_key_to_block[key];
}

const std::vector<TextureLayerInfo>& block_texture_layers() {
    return g_texture_layers;
}
