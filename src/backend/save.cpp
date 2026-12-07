#include "save.h"

#include "blocks.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <ios>
#include <limits>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr std::uint32_t REGION_MAGIC   = 0x31474552u; // "REG1" em little-endian
constexpr std::uint32_t REGION_VERSION = 1u;
constexpr int           META_VERSION   = 1;

std::uint64_t pack_region_key(int rx, int rz) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(rx)) << 32) |
           static_cast<std::uint64_t>(static_cast<std::uint32_t>(rz));
}

} // namespace

bool SaveSystem::init(const Config& cfg, int region_cols) {
    cfg_ = cfg;
    region_cols_ = std::max(1, region_cols);

    std::string safe_name = cfg_.world_name.empty() ? "mundo1" : cfg_.world_name;
    world_dir_   = fs::path("mundos") / safe_name;
    regions_dir_ = world_dir_ / "regioes";
    meta_path_   = world_dir_ / "mundo.json";

    std::error_code ec;
    fs::create_directories(regions_dir_, ec);
    if (ec) {
        std::fprintf(stderr, "[save] erro ao criar diretorio '%s': %s\n",
                     regions_dir_.string().c_str(), ec.message().c_str());
        return false;
    }

    meta_ = SavedWorldMeta{};
    meta_.seed = cfg_.seed;
    meta_.time_of_day = cfg_.day_initial_t;

    if (fs::exists(meta_path_)) {
        std::ifstream in(meta_path_);
        if (!in.is_open()) {
            std::fprintf(stderr, "[save] aviso: nao foi possivel abrir '%s'\n",
                         meta_path_.string().c_str());
        } else {
            try {
                json j;
                in >> j;
                meta_.loaded_from_disk = true;

                if (j.contains("seed") && j["seed"].is_number_unsigned()) {
                    meta_.seed = j["seed"].get<std::uint32_t>();
                    if (meta_.seed != cfg_.seed) {
                        std::fprintf(stderr,
                                     "[save] aviso: seed do mundo.json (%u) difere do config.json (%u); mantendo seed do save\n",
                                     meta_.seed, cfg_.seed);
                    }
                }

                if (j.contains("hora_do_dia") && j["hora_do_dia"].is_number()) {
                    meta_.time_of_day = j["hora_do_dia"].get<float>();
                }

                if (j.contains("jogador") && j["jogador"].is_object()) {
                    const auto& pj = j["jogador"];
                    if (pj.contains("pos") && pj["pos"].is_array() && pj["pos"].size() == 3 &&
                        pj["pos"][0].is_number() && pj["pos"][1].is_number() && pj["pos"][2].is_number()) {
                        meta_.player.px = pj["pos"][0].get<float>();
                        meta_.player.py = pj["pos"][1].get<float>();
                        meta_.player.pz = pj["pos"][2].get<float>();
                        meta_.player.valid = true;
                    }
                    if (pj.contains("rot") && pj["rot"].is_array() && pj["rot"].size() == 2 &&
                        pj["rot"][0].is_number() && pj["rot"][1].is_number()) {
                        meta_.player.yaw   = pj["rot"][0].get<float>();
                        meta_.player.pitch = pj["rot"][1].get<float>();
                    }
                }

                if (j.contains("paleta") && j["paleta"].is_object()) {
                    for (auto it = j["paleta"].begin(); it != j["paleta"].end(); ++it) {
                        if (!it.value().is_number_integer()) continue;
                        int raw_id = it.value().get<int>();
                        if (raw_id < 0 || raw_id >= block_id::MAX_BLOCKS) continue;
                        BlockID sid = static_cast<BlockID>(raw_id);
                        meta_.name_to_saved_id[it.key()] = sid;
                        meta_.saved_id_to_name[sid] = it.key();
                    }
                }
            } catch (const std::exception& e) {
                std::fprintf(stderr, "[save] erro ao ler '%s': %s\n",
                             meta_path_.string().c_str(), e.what());
            }
        }
    } else {
        // Cria mundo.json inicial com a paleta atual.
        save_world_meta(cfg_.day_initial_t, 0.0f, 0.0f, 0.0f, -90.0f, 0.0f);
    }

    return true;
}

bool SaveSystem::save_world_meta(float time_of_day,
                               float px, float py, float pz,
                               float yaw, float pitch) {
    std::error_code ec;
    fs::create_directories(regions_dir_, ec);

    json palette = json::object();
    for (int id = 0; id < block_id::MAX_BLOCKS; ++id) {
        BlockID bid = static_cast<BlockID>(id);
        if (!block_exists(bid)) continue;
        const BlockInfo& info = block_info(bid);
        if (!info.internalName.empty()) {
            palette[info.internalName] = static_cast<int>(info.id);
        }
    }

    json j;
    j["versao"]      = META_VERSION;
    j["seed"]        = meta_.seed;
    j["hora_do_dia"] = time_of_day;
    j["jogador"]     = {
        { "pos", { px, py, pz } },
        { "rot", { yaw, pitch } }
    };
    j["paleta"]      = std::move(palette);

    const fs::path tmp_path = meta_path_.string() + ".tmp";
    {
        std::ofstream out(tmp_path, std::ios::trunc);
        if (!out.is_open()) {
            std::fprintf(stderr, "[save] erro ao abrir '%s' para escrita\n",
                         tmp_path.string().c_str());
            return false;
        }
        out << j.dump(2) << "\n";
        if (!out.good()) {
            std::fprintf(stderr, "[save] erro ao escrever '%s'\n",
                         tmp_path.string().c_str());
            return false;
        }
    }

    fs::rename(tmp_path, meta_path_, ec);
    if (ec) {
        // Em alguns sistemas de arquivos pode exigir remocao previa do destino.
        fs::remove(meta_path_, ec);
        fs::rename(tmp_path, meta_path_, ec);
        if (ec) {
            std::fprintf(stderr, "[save] erro ao substituir '%s': %s\n",
                         meta_path_.string().c_str(), ec.message().c_str());
            return false;
        }
    }
    return true;
}

void SaveSystem::chunk_to_region_coords(const ChunkPos& cp, int region_cols,
                                       int& rx, int& rz, int& slot_index) {
    rx = floor_div(static_cast<int>(cp.x), region_cols);
    rz = floor_div(static_cast<int>(cp.z), region_cols);

    int lx = floor_mod(static_cast<int>(cp.x), region_cols);
    int lz = floor_mod(static_cast<int>(cp.z), region_cols);
    int cy = std::clamp(static_cast<int>(cp.y), 0, world_const::CHUNKS_Y - 1);

    slot_index = cy + lx * world_const::CHUNKS_Y +
                 lz * world_const::CHUNKS_Y * region_cols;
}

SaveSystem::RegionIndex& SaveSystem::ensure_region_index(int rx, int rz) {
    const std::uint64_t key = pack_region_key(rx, rz);
    auto it = regions_.find(key);
    if (it != regions_.end() && it->second.loaded) {
        return it->second;
    }

    RegionIndex& reg = regions_[key];
    reg.loaded = true;

    char fname[64];
    std::snprintf(fname, sizeof(fname), "r_%d_%d.bin", rx, rz);
    reg.path = regions_dir_ / fname;

    const std::size_t num_slots =
        static_cast<std::size_t>(region_cols_) *
        static_cast<std::size_t>(region_cols_) *
        static_cast<std::size_t>(world_const::CHUNKS_Y);
    reg.slots.assign(num_slots, RegionSlotEntry{0, 0});

    if (!fs::exists(reg.path)) {
        return reg;
    }

    std::ifstream in(reg.path, std::ios::binary);
    if (!in.is_open()) {
        std::fprintf(stderr, "[save] aviso: nao foi possivel ler regiao '%s'\n",
                     reg.path.string().c_str());
        return reg;
    }

    std::uint32_t magic = 0, version = 0;
    std::int32_t cols = 0, cy_count = 0;
    in.read(reinterpret_cast<char*>(&magic), sizeof(magic));
    in.read(reinterpret_cast<char*>(&version), sizeof(version));
    in.read(reinterpret_cast<char*>(&cols), sizeof(cols));
    in.read(reinterpret_cast<char*>(&cy_count), sizeof(cy_count));

    if (!in.good() || magic != REGION_MAGIC || version != REGION_VERSION ||
        cols != region_cols_ || cy_count != world_const::CHUNKS_Y) {
        std::fprintf(stderr,
                     "[save] aviso: cabecalho invalido ou incompativel em '%s'\n",
                     reg.path.string().c_str());
        reg.slots.assign(num_slots, RegionSlotEntry{0, 0});
        return reg;
    }

    for (std::size_t i = 0; i < num_slots; ++i) {
        std::uint64_t off = 0;
        std::uint32_t sz  = 0;
        in.read(reinterpret_cast<char*>(&off), sizeof(off));
        in.read(reinterpret_cast<char*>(&sz), sizeof(sz));
        if (!in.good()) break;
        reg.slots[i] = RegionSlotEntry{off, sz};
    }

    return reg;
}

bool SaveSystem::write_region_header(const RegionIndex& reg) {
    std::fstream io(reg.path, std::ios::binary | std::ios::in | std::ios::out);
    if (!io.is_open()) {
        std::ofstream create(reg.path, std::ios::binary | std::ios::out);
        if (!create.is_open()) {
            std::fprintf(stderr, "[save] erro ao criar arquivo de regiao '%s'\n",
                         reg.path.string().c_str());
            return false;
        }
        create.close();
        io.open(reg.path, std::ios::binary | std::ios::in | std::ios::out);
        if (!io.is_open()) return false;
    }

    io.seekp(0, std::ios::beg);
    const std::uint32_t magic   = REGION_MAGIC;
    const std::uint32_t version = REGION_VERSION;
    const std::int32_t  cols    = static_cast<std::int32_t>(region_cols_);
    const std::int32_t  cy_cnt  = static_cast<std::int32_t>(world_const::CHUNKS_Y);

    io.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
    io.write(reinterpret_cast<const char*>(&version), sizeof(version));
    io.write(reinterpret_cast<const char*>(&cols), sizeof(cols));
    io.write(reinterpret_cast<const char*>(&cy_cnt), sizeof(cy_cnt));

    for (const auto& slot : reg.slots) {
        io.write(reinterpret_cast<const char*>(&slot.offset), sizeof(slot.offset));
        io.write(reinterpret_cast<const char*>(&slot.size), sizeof(slot.size));
    }

    return io.good();
}

std::vector<std::uint8_t> SaveSystem::rle_compress(const std::uint8_t* data,
                                                   std::size_t count) {
    // Formato de runs:
    //   uint8_t header:
    //     bit 7 == 0: run repetido de (header + 1) bytes (1..128), seguido de 1 byte valor
    //     bit 7 == 1: run literal de ((header & 0x7F) + 1) bytes (1..128), seguido dos N bytes
    std::vector<std::uint8_t> out;
    out.reserve(count / 2 + 64);

    std::size_t i = 0;
    while (i < count) {
        std::size_t run_len = 1;
        while (i + run_len < count && run_len < 128 && data[i + run_len] == data[i]) {
            ++run_len;
        }

        if (run_len >= 3) {
            out.push_back(static_cast<std::uint8_t>(run_len - 1));
            out.push_back(data[i]);
            i += run_len;
        } else {
            std::size_t lit_start = i;
            std::size_t lit_len = 0;
            while (i + lit_len < count && lit_len < 128) {
                std::size_t ahead = 1;
                while (i + lit_len + ahead < count && ahead < 3 &&
                       data[i + lit_len + ahead] == data[i + lit_len]) {
                    ++ahead;
                }
                if (ahead >= 3 && lit_len > 0) break;
                ++lit_len;
                if (ahead >= 3) break;
            }
            out.push_back(static_cast<std::uint8_t>(0x80u | (lit_len - 1)));
            out.insert(out.end(), data + lit_start, data + lit_start + lit_len);
            i += lit_len;
        }
    }
    return out;
}

bool SaveSystem::rle_decompress(const std::uint8_t* src, std::size_t src_size,
                                std::uint8_t* dst, std::size_t dst_count) {
    std::size_t si = 0;
    std::size_t di = 0;

    while (si < src_size && di < dst_count) {
        const std::uint8_t hdr = src[si++];
        const std::size_t len = static_cast<std::size_t>(hdr & 0x7Fu) + 1;

        if ((hdr & 0x80u) == 0) {
            if (si >= src_size) return false;
            const std::uint8_t val = src[si++];
            const std::size_t n = std::min(len, dst_count - di);
            std::fill_n(dst + di, n, val);
            di += n;
        } else {
            const std::size_t n = std::min(len, dst_count - di);
            if (si + n > src_size) return false;
            std::copy_n(src + si, n, dst + di);
            si += n;
            di += n;
        }
    }

    return di == dst_count;
}

void SaveSystem::remap_loaded_blocks(std::uint8_t* blocks, std::size_t count) {
    if (meta_.saved_id_to_name[block_id::AR].empty() &&
        meta_.name_to_saved_id.empty()) {
        // Sem paleta salva: apenas garante que IDs inexistentes virem AR.
        for (std::size_t i = 0; i < count; ++i) {
            if (!block_exists(static_cast<BlockID>(blocks[i]))) {
                blocks[i] = block_id::AR;
            }
        }
        return;
    }

    // Tabela rapida saved_id -> current_id (256 entradas).
    BlockID table[block_id::MAX_BLOCKS]{};
    bool mapped[block_id::MAX_BLOCKS]{};

    for (int sid = 0; sid < block_id::MAX_BLOCKS; ++sid) {
        const std::string& internal_name = meta_.saved_id_to_name[sid];
        if (internal_name.empty()) {
            table[sid] = block_exists(static_cast<BlockID>(sid))
                             ? static_cast<BlockID>(sid)
                             : block_id::AR;
            mapped[sid] = true;
            continue;
        }

        BlockID cur_id = block_id::AR;
        if (block_find_id(internal_name, cur_id)) {
            table[sid] = cur_id;
        } else {
            table[sid] = block_id::AR;
            if (warned_missing_blocks_.insert(internal_name).second) {
                std::fprintf(stderr,
                             "[save] aviso: bloco '%s' do mundo salvo nao existe mais; convertendo para 'ar'\n",
                             internal_name.c_str());
            }
        }
        mapped[sid] = true;
    }

    for (std::size_t i = 0; i < count; ++i) {
        const std::uint8_t raw = blocks[i];
        blocks[i] = mapped[raw] ? table[raw] : block_id::AR;
    }
}

bool SaveSystem::try_load_chunk(Chunk& out_chunk) {
    if (out_chunk.pos.y < 0 || out_chunk.pos.y >= world_const::CHUNKS_Y) {
        return false;
    }

    int rx = 0, rz = 0, slot_idx = 0;
    chunk_to_region_coords(out_chunk.pos, region_cols_, rx, rz, slot_idx);

    RegionIndex& reg = ensure_region_index(rx, rz);
    if (slot_idx < 0 || slot_idx >= static_cast<int>(reg.slots.size())) {
        return false;
    }

    const RegionSlotEntry& slot = reg.slots[slot_idx];
    if (slot.offset == 0 || slot.size == 0 || !fs::exists(reg.path)) {
        return false;
    }

    std::ifstream in(reg.path, std::ios::binary);
    if (!in.is_open()) {
        return false;
    }

    in.seekg(static_cast<std::streamoff>(slot.offset), std::ios::beg);
    if (!in.good()) {
        return false;
    }

    std::vector<std::uint8_t> comp(slot.size);
    in.read(reinterpret_cast<char*>(comp.data()), static_cast<std::streamsize>(slot.size));
    if (!in.good()) {
        std::fprintf(stderr, "[save] erro ao ler dados do chunk (%d,%d,%d) em '%s'\n",
                     out_chunk.pos.x, out_chunk.pos.y, out_chunk.pos.z,
                     reg.path.string().c_str());
        return false;
    }

    if (!rle_decompress(comp.data(), comp.size(),
                        out_chunk.blocks.get(),
                        static_cast<std::size_t>(world_const::CHUNK_VOLUME))) {
        std::fprintf(stderr, "[save] erro ao descomprimir RLE do chunk (%d,%d,%d)\n",
                     out_chunk.pos.x, out_chunk.pos.y, out_chunk.pos.z);
        return false;
    }

    remap_loaded_blocks(out_chunk.blocks.get(),
                        static_cast<std::size_t>(world_const::CHUNK_VOLUME));

    out_chunk.generated = true;
    out_chunk.dirty     = false;
    out_chunk.needsMesh = true;
    return true;
}

void SaveSystem::enqueue_chunk_save(const Chunk& chunk, bool force) {
    if (!chunk.generated) return;
    if (chunk.pos.y < 0 || chunk.pos.y >= world_const::CHUNKS_Y) return;

    int rx = 0, rz = 0, slot_idx = 0;
    chunk_to_region_coords(chunk.pos, region_cols_, rx, rz, slot_idx);
    RegionIndex& reg = ensure_region_index(rx, rz);
    const bool already_on_disk = (slot_idx >= 0 &&
                                  slot_idx < static_cast<int>(reg.slots.size()) &&
                                  reg.slots[slot_idx].offset != 0 &&
                                  reg.slots[slot_idx].size != 0);

    if (!force && !chunk.dirty && already_on_disk) {
        return;
    }

    if (!queued_set_.insert(chunk.pos).second) {
        // Ja esta na fila: atualiza o snapshot de blocos para o mais recente.
        for (auto& item : save_queue_) {
            if (item.pos == chunk.pos) {
                std::copy_n(chunk.blocks.get(),
                            static_cast<std::size_t>(world_const::CHUNK_VOLUME),
                            item.blocks.begin());
                return;
            }
        }
    }

    PendingChunkSave item;
    item.pos = chunk.pos;
    item.blocks.assign(chunk.blocks.get(),
                       chunk.blocks.get() + world_const::CHUNK_VOLUME);
    save_queue_.push_back(std::move(item));
}

bool SaveSystem::write_single_chunk(const PendingChunkSave& item) {
    int rx = 0, rz = 0, slot_idx = 0;
    chunk_to_region_coords(item.pos, region_cols_, rx, rz, slot_idx);

    RegionIndex& reg = ensure_region_index(rx, rz);
    if (slot_idx < 0 || slot_idx >= static_cast<int>(reg.slots.size())) {
        return false;
    }

    std::vector<std::uint8_t> comp = rle_compress(item.blocks.data(), item.blocks.size());
    if (comp.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
        return false;
    }
    const std::uint32_t new_size = static_cast<std::uint32_t>(comp.size());

    if (!fs::exists(reg.path)) {
        if (!write_region_header(reg)) return false;
    }

    std::fstream io(reg.path, std::ios::binary | std::ios::in | std::ios::out);
    if (!io.is_open()) {
        std::fprintf(stderr, "[save] erro ao abrir regiao '%s' para escrita\n",
                     reg.path.string().c_str());
        return false;
    }

    RegionSlotEntry& slot = reg.slots[slot_idx];
    bool header_changed = false;

    if (slot.offset != 0 && new_size <= slot.size) {
        // Cabe no espaco antigo: sobrescreve in-place.
        io.seekp(static_cast<std::streamoff>(slot.offset), std::ios::beg);
        io.write(reinterpret_cast<const char*>(comp.data()),
                 static_cast<std::streamsize>(new_size));
        if (!io.good()) return false;
        if (slot.size != new_size) {
            slot.size = new_size;
            header_changed = true;
        }
    } else {
        // Anexa ao final do arquivo.
        io.seekp(0, std::ios::end);
        const std::streamoff end_pos = io.tellp();
        if (end_pos < 0) return false;

        slot.offset = static_cast<std::uint64_t>(end_pos);
        slot.size   = new_size;
        io.write(reinterpret_cast<const char*>(comp.data()),
                 static_cast<std::streamsize>(new_size));
        if (!io.good()) return false;
        header_changed = true;
    }

    io.flush();
    io.close();

    if (header_changed) {
        return write_region_header(reg);
    }
    return true;
}

int SaveSystem::process_save_queue(int budget) {
    int written = 0;
    while (written < budget && !save_queue_.empty()) {
        PendingChunkSave item = std::move(save_queue_.front());
        save_queue_.pop_front();
        queued_set_.erase(item.pos);

        if (write_single_chunk(item)) {
            ++written;
        }
    }
    return written;
}

void SaveSystem::flush_all(float time_of_day,
                           float px, float py, float pz,
                           float yaw, float pitch,
                           const std::unordered_map<ChunkPos, Chunk, ChunkPosHash>* active_chunks) {
    if (active_chunks) {
        for (const auto& kv : *active_chunks) {
            enqueue_chunk_save(kv.second, /*force=*/false);
        }
    }

    process_save_queue(std::numeric_limits<int>::max());
    save_world_meta(time_of_day, px, py, pz, yaw, pitch);
}