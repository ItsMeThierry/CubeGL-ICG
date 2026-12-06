#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Registro de blocos (Block Factory a partir de JSONs em blocos/).
// Tabela somente leitura depois da inicializacao; compartilhada pelas threads.
using BlockID = std::uint8_t;

namespace block_id {
constexpr BlockID AR = 0;
constexpr int     MAX_BLOCKS = 256;
constexpr int     MAX_TEXTURES = 256;
} // namespace block_id

enum class BlockModel : std::uint8_t {
    Cubo = 0,
    Cruz = 1,
    Nenhum = 2
};

enum class BlockTransparency : std::uint8_t {
    Nenhuma = 0,
    Recortada = 1,
    Translucida = 2
};

struct BlockInfo {
    BlockID id = 0;
    bool    registered = false;

    std::string internalName; // nome do arquivo sem .json
    std::string name;         // nome de exibicao (HUD)

    BlockModel        modelo        = BlockModel::Cubo;
    bool              opaco         = false;
    BlockTransparency transparencia = BlockTransparency::Nenhuma;
    bool              projetaSombra = false;
    bool              cullaIguais   = false;
    bool              substituivel  = false;
    bool              submerso      = false;

    std::string aoQuebrarName = "ar";
    BlockID     aoQuebrar     = block_id::AR;

    bool colocavel = false;
    int  tecla     = 0; // 1..9 se colocavel

    bool  hasLight = false;
    float lightR   = 0.0f;
    float lightG   = 0.0f;
    float lightB   = 0.0f;

    float emissao = 0.0f; // 0..1

    // Campos derivados (secao 4.2)
    bool ocluiVizinhos = false; // opaco && modelo == Cubo
    bool bloqueiaCeu   = false; // opaco

    // Camadas no GL_TEXTURE_2D_ARRAY
    std::uint8_t texTop    = 0;
    std::uint8_t texBottom = 0;
    std::uint8_t texEast   = 0;
    std::uint8_t texWest   = 0;
    std::uint8_t texSouth  = 0;
    std::uint8_t texNorth  = 0;
    std::uint8_t texUnique = 0;

    bool emits_light() const { return hasLight; }
    bool is_cutout() const { return transparencia == BlockTransparency::Recortada; }
    bool is_translucent() const { return transparencia == BlockTransparency::Translucida; }
    bool is_transparent_mesh() const { return transparencia != BlockTransparency::Nenhuma; }
};

struct TextureLayerInfo {
    std::string relativePath; // relativo a textures_dir
    std::string fullPath;     // caminho completo no disco
    float       emissao = 0.0f;
};

// Carrega todos os .json de `blocks_dir`, valida campos e texturas em
// `textures_dir` (PNGs de `texels_per_block` x `texels_per_block`), e monta
// a tabela somente-leitura. Deve ser chamada antes de iniciar as threads.
bool blocks_init(const std::string& blocks_dir = "blocos",
                 const std::string& textures_dir = "assets/texturas",
                 int texels_per_block = 16,
                 bool require_ice = false);

// Acesso somente leitura.
const BlockInfo& block_info(BlockID id);
bool block_exists(BlockID id);
bool block_find_id(const std::string& internal_name, BlockID& out_id);
BlockID block_id_or(const std::string& internal_name, BlockID fallback = block_id::AR);

// Bloco associado a tecla 1..9 (retorna AR se nao houver bloco mapeado).
BlockID block_for_key(int key);

// Lista ordenada de texturas unicas para montagem do GL_TEXTURE_2D_ARRAY.
const std::vector<TextureLayerInfo>& block_texture_layers();

inline bool block_is_opaque(BlockID id)      { return block_info(id).opaco; }
inline bool block_is_transparent(BlockID id) { return block_info(id).is_transparent_mesh(); }
inline bool block_is_air(BlockID id)         { return id == block_id::AR; }
inline bool block_emits_light(BlockID id)    { return block_info(id).emits_light(); }
inline bool block_is_placeable(BlockID id)   { return block_info(id).colocavel; }
