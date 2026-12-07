#pragma once

#include "chunk.h"
#include "config.h"
#include "types.h"

#include <array>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct SavedPlayerState {
    bool  valid = false;
    float px = 0.0f, py = 0.0f, pz = 0.0f;
    float yaw = -90.0f, pitch = 0.0f;
};

struct SavedWorldMeta {
    bool             loaded_from_disk = false;
    std::uint32_t    seed = 0;
    float            time_of_day = 0.35f;
    SavedPlayerState player;
    // Mapeamento lido do mundo.json: nome_interno -> id_salvo_no_arquivo
    std::unordered_map<std::string, BlockID> name_to_saved_id;
    // Tabela reversa para o chunk atual: id_salvo -> nome_interno
    std::array<std::string, block_id::MAX_BLOCKS> saved_id_to_name{};
};

struct RegionSlotEntry {
    std::uint64_t offset = 0;
    std::uint32_t size   = 0;
};

class SaveSystem {
public:
    SaveSystem() = default;

    // Inicializa diretorios (mundos/<nome>/regioes) e carrega/cria mundo.json.
    // Deve ser chamado na inicializacao do backend antes de iniciar as threads.
    bool init(const Config& cfg, int region_cols = 8);

    // Tenta carregar um chunk de regioes/r_<rx>_<rz>.bin.
    // Se existir, preenche `out_chunk.blocks`, traduz IDs via paleta do mundo,
    // marca `generated = true`, `dirty = false`, `needsMesh = true` e retorna true.
    bool try_load_chunk(Chunk& out_chunk);

    // Enfileira um chunk ja gerado para gravacao (ex.: ao sair da regiao ou no encerramento).
    // Se `force` for falso, so enfileira se ainda nao estiver no arquivo ou se `chunk.dirty`.
    void enqueue_chunk_save(const Chunk& chunk, bool force = false);

    // Processa ate `budget` chunks pendentes da fila de gravacao.
    int process_save_queue(int budget);

    // Atualiza e grava o mundo.json (seed, hora do dia, jogador e paleta atual).
    bool save_world_meta(float time_of_day,
                         float px, float py, float pz,
                         float yaw, float pitch);

    // Grava todos os chunks pendentes e atualiza o mundo.json (usar no encerramento).
    void flush_all(float time_of_day,
                   float px, float py, float pz,
                   float yaw, float pitch,
                   const std::unordered_map<ChunkPos, Chunk, ChunkPosHash>* active_chunks = nullptr);

    const SavedWorldMeta& meta() const { return meta_; }
    const std::filesystem::path& world_dir() const { return world_dir_; }
    const std::filesystem::path& regions_dir() const { return regions_dir_; }
    std::size_t pending_saves() const { return save_queue_.size(); }

private:
    struct PendingChunkSave {
        ChunkPos pos{};
        std::vector<std::uint8_t> blocks;
    };

    struct RegionIndex {
        bool loaded = false;
        std::filesystem::path path;
        std::vector<RegionSlotEntry> slots; // tamanho = region_cols * region_cols * CHUNKS_Y
    };

    static void chunk_to_region_coords(const ChunkPos& cp, int region_cols,
                                       int& rx, int& rz, int& slot_index);

    RegionIndex& ensure_region_index(int rx, int rz);
    bool write_region_header(const RegionIndex& reg);
    bool write_single_chunk(const PendingChunkSave& item);

    // Compressao e descompressao RLE simples sobre CHUNK_VOLUME bytes.
    static std::vector<std::uint8_t> rle_compress(const std::uint8_t* data, std::size_t count);
    static bool rle_decompress(const std::uint8_t* src, std::size_t src_size,
                               std::uint8_t* dst, std::size_t dst_count);

    // Traduz IDs salvos no disco para os IDs atuais do registro de blocos.
    void remap_loaded_blocks(std::uint8_t* blocks, std::size_t count);

    Config cfg_;
    int region_cols_ = 8;
    std::filesystem::path world_dir_;
    std::filesystem::path regions_dir_;
    std::filesystem::path meta_path_;

    SavedWorldMeta meta_;
    std::unordered_map<std::uint64_t, RegionIndex> regions_;

    std::deque<PendingChunkSave> save_queue_;
    std::unordered_set<ChunkPos, ChunkPosHash> queued_set_;
    std::unordered_set<std::string> warned_missing_blocks_;
};