// Mirror's Edge launcher: finding the game files and putting them in game_root (setup.h).
#include "setup.h"

#include <fcntl.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <map>

namespace fs = std::filesystem;

namespace {

constexpr uint64_t kSector = 2048;
constexpr char kMagic[] = "MICROSOFT*XBOX*MEDIA";  // the XDVDFS volume descriptor, 32 sectors into the partition
constexpr size_t kMagicLen = 20;
constexpr size_t kChunk = 4 << 20;
constexpr uint32_t kMaxDirBytes = 64 << 20;  // a directory table larger than this is a damaged image

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower((unsigned char)c));
  return s;
}

// ---- A disc image in one file or in parts --------------------------------------------------------------------------

class Disc {
 public:
  ~Disc() {
    for (auto& p : parts_) close(p.fd);
  }
  bool Open(const std::vector<std::string>& files, std::string* error) {
    uint64_t start = 0;
    for (const auto& f : files) {
      const int fd = open(f.c_str(), O_RDONLY);
      if (fd < 0) {
        *error = "Can't open " + f;
        return false;
      }
      const off_t size = lseek(fd, 0, SEEK_END);
      parts_.push_back({fd, start, uint64_t(size < 0 ? 0 : size)});
      start += parts_.back().size;
    }
    size_ = start;
    return true;
  }
  bool Read(uint64_t offset, void* buf, size_t size) {
    auto* out = static_cast<uint8_t*>(buf);
    for (auto& p : parts_) {
      if (size == 0) break;
      if (offset >= p.start + p.size) continue;
      const uint64_t in = offset - p.start;
      const size_t n = size_t(std::min<uint64_t>(size, p.size - in));
      if (lseek(p.fd, off_t(in), SEEK_SET) < 0) return false;
      for (size_t got = 0; got < n;) {
        const ssize_t r = read(p.fd, out + got, n - got);
        if (r <= 0) return false;
        got += size_t(r);
      }
      out += n, offset += n, size -= n;
    }
    return size == 0;
  }
  uint64_t size() const { return size_; }

 private:
  struct Part {
    int fd;
    uint64_t start, size;
  };
  std::vector<Part> parts_;
  uint64_t size_ = 0;
};

// ---- XDVDFS ---------------------------------------------------------------------------------------------------------

struct Entry {
  std::string path;  // relative, '/' separated
  uint32_t sector = 0, size = 0;
  bool dir = false;
};

uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t U32(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24); }
uint32_t B32(const uint8_t* p) { return uint32_t(uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]); }

bool SafeName(const std::string& n) {
  if (n.empty() || n == "." || n == "..") return false;
  for (unsigned char c : n)
    if (c < 0x20 || c == '/' || c == '\\' || c == ':') return false;
  return true;
}

// Where the game partition starts: XGD2 (most discs), XGD3, XGD1, or an image of the partition alone.
bool FindBase(Disc& d, uint64_t* base) {
  for (uint64_t b : {0x0FD90000ull, 0x02080000ull, 0x18300000ull, 0ull}) {
    char m[kMagicLen];
    if (d.Read(b + 32 * kSector, m, kMagicLen) && std::memcmp(m, kMagic, kMagicLen) == 0) {
      *base = b;
      return true;
    }
  }
  return false;
}

// Every directory and file, parents before children. Each directory table is a binary tree of entries.
bool ListDisc(Disc& d, uint64_t* base, std::vector<Entry>* out, std::string* error) {
  if (!FindBase(d, base)) {
    *error = "Not an Xbox 360 disc image. Convert CCI or GOD to a plain .iso first.";
    return false;
  }
  uint8_t vd[kSector];
  if (!d.Read(*base + 32 * kSector, vd, kSector)) {
    *error = "The image is cut short.";
    return false;
  }
  struct Dir {
    uint32_t sector, size;
    std::string prefix;
  };
  std::vector<Dir> dirs{{U32(vd + 0x14), U32(vd + 0x18), ""}};
  std::vector<uint8_t> table;
  while (!dirs.empty()) {
    const Dir dir = dirs.back();
    dirs.pop_back();
    if (dir.size == 0) continue;
    if (dir.size > kMaxDirBytes) {
      *error = "A damaged directory in the image.";
      return false;
    }
    table.resize(dir.size);
    if (!d.Read(*base + dir.sector * kSector, table.data(), dir.size)) {
      *error = "The image is cut short (a directory past its end).";
      return false;
    }
    std::vector<uint32_t> stack{0};
    std::vector<bool> seen(dir.size / 4 + 1);
    std::vector<Entry> here;
    while (!stack.empty()) {
      const uint32_t off = stack.back();
      stack.pop_back();
      if (off + 14 > dir.size || seen[off / 4]) continue;
      seen[off / 4] = true;
      const uint8_t* e = table.data() + off;
      if (U32(e) == 0xFFFFFFFF && U32(e + 4) == 0xFFFFFFFF) continue;  // padding: an empty folder's table is all 0xFF
      for (uint16_t child : {U16(e), U16(e + 2)})
        if (child != 0 && child != 0xFFFF) stack.push_back(uint32_t(child) * 4);
      const uint8_t name_len = e[13];
      if (name_len == 0 || off + 14 + name_len > dir.size) continue;
      Entry en;
      en.sector = U32(e + 4);
      en.size = U32(e + 8);
      en.dir = (e[12] & 0x10) != 0;
      const std::string name(reinterpret_cast<const char*>(e + 14), name_len);
      if (!SafeName(name)) {
        *error = "A file name in the image is not safe to write: " + name;
        return false;
      }
      en.path = dir.prefix.empty() ? name : dir.prefix + "/" + name;
      if (dir.prefix.empty() && name == "$SystemUpdate") continue;  // the console's update: the game never reads it
      here.push_back(std::move(en));
    }
    std::sort(here.begin(), here.end(), [](const Entry& a, const Entry& b) { return a.path > b.path; });
    for (const auto& en : here) {
      out->push_back(en);
      if (en.dir) dirs.push_back({en.sector, en.size, en.path});
    }
  }
  return true;
}

// ---- default.xex ------------------------------------------------------------------------------------------------------

// `read(offset, buf, size)` reads the file. The title id is in the header's execution info (optional header 0x40006).
template <typename Read>
XexCheck CheckXex(uint64_t size, Read read) {
  std::vector<uint8_t> buf(kChunk);
  const size_t head = size_t(std::min<uint64_t>(size, 0x10000));
  if (head < 0x18 || !read(0, buf.data(), head) || std::memcmp(buf.data(), "XEX2", 4) != 0) return XexCheck::kNotXex;
  const uint32_t count = B32(&buf[0x14]);
  uint32_t title = 0;
  for (uint32_t i = 0; i < count && 0x18 + i * 8 + 8 <= head; ++i) {
    const uint32_t key = B32(&buf[0x18 + i * 8]), value = B32(&buf[0x18 + i * 8 + 4]);
    if (key == 0x00040006 && value + 16 <= head) title = B32(&buf[value + 12]);
  }
  if (title != kTitleId) return XexCheck::kOtherGame;
  uLong crc = crc32(0, nullptr, 0);
  for (uint64_t off = 0; off < size;) {
    const size_t n = size_t(std::min<uint64_t>(kChunk, size - off));
    if (!read(off, buf.data(), n)) return XexCheck::kNotXex;
    crc = crc32(crc, buf.data(), uInt(n));
    off += n;
  }
  return crc == kXexCrc32 ? XexCheck::kGood : XexCheck::kOtherVersion;
}

XexCheck CheckXexFile(const std::string& path) {
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return XexCheck::kMissing;
  const off_t size = lseek(fd, 0, SEEK_END);
  const XexCheck c = CheckXex(uint64_t(size < 0 ? 0 : size), [fd](uint64_t off, void* b, size_t n) {
    if (lseek(fd, off_t(off), SEEK_SET) < 0) return false;
    for (size_t got = 0; got < n;) {
      const ssize_t r = read(fd, static_cast<uint8_t*>(b) + got, n - got);
      if (r <= 0) return false;
      got += size_t(r);
    }
    return true;
  });
  close(fd);
  return c;
}

bool IsDir(const std::string& p) {
  std::error_code ec;
  return fs::is_directory(p, ec);
}
bool Exists(const std::string& p) {
  std::error_code ec;
  return fs::exists(p, ec);
}
// The file's size, or UINT64_MAX when it isn't there.
uint64_t FileBytes(const std::string& p) {
  std::error_code ec;
  const uint64_t n = fs::file_size(p, ec);
  return ec ? UINT64_MAX : n;
}

// Writes the image's files under out_dir. `progress(bytes)` after each chunk; stops (false, no error) on `cancel`.
template <typename Progress>
bool ExtractAll(Disc& d, uint64_t base, const std::vector<Entry>& entries, const std::string& out_dir,
                const std::atomic<bool>* cancel, Progress progress, std::string* error) {
  std::vector<uint8_t> buf(kChunk);
  std::error_code ec;
  fs::create_directories(out_dir, ec);
  for (const auto& e : entries) {
    if (cancel && *cancel) return false;
    const std::string dest = out_dir + "/" + e.path;
    if (e.dir) {
      fs::create_directories(dest, ec);
      continue;
    }
    progress(0, e.path);
    const int fd = open(dest.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
      *error = "Can't write " + dest + ": " + std::strerror(errno);
      return false;
    }
    if (e.size) (void)ftruncate(fd, off_t(e.size));  // the file's size at once: fewer FAT updates on the card
    bool ok = true;
    for (uint64_t off = 0; ok && off < e.size;) {
      if (cancel && *cancel) {
        close(fd);
        return false;
      }
      const size_t n = size_t(std::min<uint64_t>(kChunk, e.size - off));
      if (!d.Read(base + e.sector * kSector + off, buf.data(), n)) {
        *error = "The image is cut short (" + e.path + " is past its end).";
        ok = false;
        break;
      }
      for (size_t put = 0; put < n;) {
        const ssize_t w = write(fd, buf.data() + put, n - put);
        if (w <= 0) {
          *error = "Can't write " + dest + ": " + std::strerror(errno) + ". Is the card full?";
          ok = false;
          break;
        }
        put += size_t(w);
      }
      off += n;
      progress(n, e.path);
    }
    if (close(fd) != 0 && ok) {
      *error = "Can't write " + dest + ": " + std::strerror(errno);
      ok = false;
    }
    if (!ok) return false;
  }
  return true;
}

// Moves an existing game_root out of the way (game_root.old, .old2 ...). An empty one is removed.
bool KeepOld(const std::string& game_root, std::string* msg) {
  if (!Exists(game_root)) return true;
  std::error_code ec;
  if (IsDir(game_root) && fs::is_empty(game_root, ec) && fs::remove(game_root, ec)) return true;
  for (int i = 1; i < 100; ++i) {
    const std::string old = game_root + ".old" + (i > 1 ? std::to_string(i) : "");
    if (Exists(old)) continue;
    if (std::rename(game_root.c_str(), old.c_str()) == 0) return true;
    *msg = "Can't rename the old game_root: " + std::string(std::strerror(errno));
    return false;
  }
  *msg = "Too many game_root.old folders: delete some.";
  return false;
}

std::string Join(const std::string& dir, const std::string& name) {
  return dir.empty() || dir.back() == '/' ? dir + name : dir + "/" + name;
}

}  // namespace

const char* XexCheckText(XexCheck c) {
  switch (c) {
    case XexCheck::kMissing: return "no default.xex";
    case XexCheck::kNotXex: return "default.xex is damaged";
    case XexCheck::kOtherGame: return "not Mirror's Edge";
    case XexCheck::kOtherVersion: return "wrong release (needs media id 426CA5A2)";
    case XexCheck::kGood: return "Mirror's Edge, right release";
  }
  return "";
}

Paths MakePaths(const std::string& sd) {
  Paths p;
  p.sd = sd.empty() || sd.back() == '/' ? sd : sd + "/";
#ifndef LAUNCHER_GAME_DIR
#define LAUNCHER_GAME_DIR "switch/mirrorsedge-nx/"  // a console test build points it elsewhere (README)
#endif
  p.game_dir = p.sd + LAUNCHER_GAME_DIR;
  p.game_root = p.game_dir + "game_root";
  p.game_nro = p.game_dir + "mirrorsedge-nx.nro";
#ifdef __SWITCH__
  p.nand_dir = "nand:/mirrorsedge-nx/";  // main mounts the user partition as nand:
#else
  p.nand_dir = p.sd + "_nand/mirrorsedge-nx/";  // a folder stands in for it
#endif
  p.nand_root = p.nand_dir + "game_root";
  return p;
}

Installed CheckInstalled(const Paths& p) {
  Installed i;
  i.on_nand = IsDir(p.nand_root + "/TdGame");
  const std::string& root = i.on_nand ? p.nand_root : p.game_root;
  i.xex = CheckXexFile(root + "/default.xex");
  i.has_tdgame = IsDir(root + "/TdGame");
  return i;
}

std::vector<Source> FindSources(const Paths& p) {
  std::vector<Source> out;
  const std::vector<std::string> dirs = {p.game_dir, p.sd + "switch/mirrorsedge-launcher/", p.sd};
  for (const auto& dir : dirs) {
    std::error_code ec;
    if (!IsDir(dir)) continue;
    // The scan folder itself holding the disc's files (copied next to the NRO).
    if (Exists(Join(dir, "default.xex"))) {
      Source s;
      s.kind = Source::kFolder;
      s.dir = dir;
      s.loose = true;
      s.name = "default.xex and TdGame";
      s.where = dir.size() > p.sd.size() ? dir.substr(p.sd.size()) : "the SD root";
      s.xex = CheckXexFile(Join(dir, "default.xex"));
      out.push_back(std::move(s));
    }
    std::map<std::string, std::map<unsigned long, std::string>> split;  // name.iso -> part number -> file
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
      const std::string name = it->path().filename().string();
      const std::string path = Join(dir, name);
      const std::string lower = Lower(name);
      if (IsDir(path)) {
        if (lower == "game_root" || lower.rfind("game_root.", 0) == 0 || lower == "switch") continue;
        if (!Exists(Join(path, "default.xex"))) continue;
        Source s;
        s.kind = Source::kFolder;
        s.dir = path;
        s.name = name;
        s.where = dir.size() > p.sd.size() ? dir.substr(p.sd.size()) : "the SD root";
        s.xex = CheckXexFile(Join(path, "default.xex"));
        out.push_back(std::move(s));
        continue;
      }
      if (lower.size() > 4 && lower.compare(lower.size() - 4, 4, ".iso") == 0) {
        split[path][0] = path;
        continue;
      }
      const size_t dot = lower.rfind('.');
      if (dot != std::string::npos && dot >= 4 && dot + 1 < lower.size() &&
          lower.compare(dot - 4, 4, ".iso") == 0 &&
          std::all_of(lower.begin() + long(dot) + 1, lower.end(), [](char c) { return std::isdigit((unsigned char)c); }))
        split[Join(dir, name.substr(0, dot)) + "*"][std::stoul(lower.substr(dot + 1)) + 1] = path;
    }
    for (const auto& [key, parts] : split) {
      Source s;
      s.kind = Source::kImage;
      for (const auto& [n, f] : parts) s.parts.push_back(f);
      s.name = fs::path(key.back() == '*' ? key.substr(0, key.size() - 1) : key).filename().string();
      if (key.back() == '*') s.name += " (" + std::to_string(parts.size()) + " parts)";
      s.where = dir.size() > p.sd.size() ? dir.substr(p.sd.size()) : "the SD root";
      Disc d;
      uint64_t base = 0;
      std::vector<Entry> entries;
      if (!d.Open(s.parts, &s.error) || !ListDisc(d, &base, &entries, &s.error)) {
        out.push_back(std::move(s));
        continue;
      }
      for (const auto& e : entries) {
        if (e.dir) continue;
        s.bytes += e.size;
        ++s.files;
        if (Lower(e.path) == "default.xex")
          s.xex = CheckXex(e.size, [&](uint64_t off, void* b, size_t n) {
            return d.Read(base + e.sector * kSector + off, b, n);
          });
      }
      out.push_back(std::move(s));
    }
  }
  return out;
}

uint64_t FreeBytes(const std::string& path) {
  struct statvfs st;
  if (statvfs(path.c_str(), &st) != 0) return UINT64_MAX;
  return uint64_t(st.f_bavail) * uint64_t(st.f_frsize ? st.f_frsize : st.f_bsize);
}

// ---- The install ----------------------------------------------------------------------------------------------------

Install::~Install() {
  cancel_ = true;
  if (thread_.joinable()) thread_.join();
}

void Install::Start(const Paths& p, const Source& s) {
  if (thread_.joinable()) thread_.join();
  cancel_ = false, ok_ = false, finished_ = false;
  done_bytes_ = 0, total_bytes_ = s.bytes;
  SetCurrent("");
  move_ = false;
  thread_ = std::thread(&Install::Run, this, p, s);
}

void Install::StartMove(const Paths& p, bool to_nand) {
  if (thread_.joinable()) thread_.join();
  cancel_ = false, ok_ = false, finished_ = false, move_ = true;
  done_bytes_ = 0, total_bytes_ = 0;
  SetCurrent("");
  thread_ = std::thread([this, p, to_nand] {
    std::string msg;
    const bool ok = Move(p, to_nand, &msg);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      message_ = msg;
    }
    ok_ = ok;
    finished_ = true;
  });
}

bool Install::Move(const Paths& p, bool to_nand, std::string* msg) {
  const std::string& from = to_nand ? p.game_root : p.nand_root;
  const std::string& to = to_nand ? p.nand_root : p.game_root;
  const std::string there_name = to_nand ? "in system memory" : "on the SD card";  // where the files go
  const std::string here_name = to_nand ? "on the SD card" : "in system memory";   // where they are
  std::error_code ec;
  if (IsDir(to) && !KeepOld(to, msg)) return false;  // an SD game_root left beside the NAND one: game_root.old
  const std::string partial = to + ".partial";
  std::vector<std::pair<std::string, uint64_t>> files;  // path inside game_root, size
  uint64_t total = 0, done = 0;                          // done: copied by an earlier, stopped move
  for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->is_regular_file(ec)) continue;
    const uint64_t n = it->file_size(ec);
    // Not fs::relative: it goes through canonical(), which fails on the Switch's sdmc: / nand: paths (an empty name).
    std::string rel = it->path().generic_string().substr(from.size() + 1);
    total += n;
    if (FileBytes(partial + "/" + rel) == n) done += n;
    files.emplace_back(std::move(rel), n);
  }
  if (ec || files.empty()) {
    *msg = "Can't read the game files " + here_name + " (" + from + ").";
    return false;
  }
  total_bytes_ = total, done_bytes_ = done;
  fs::create_directories(partial, ec);
  const uint64_t keep = to_nand ? 2ull << 30 : 64ull << 20;  // system memory: room for saves, updates, games
  const uint64_t free = FreeBytes(to_nand ? p.nand_dir : p.game_dir);
  if (free == UINT64_MAX ? to_nand : free < total - done + keep) {
    char b[240];
    std::snprintf(b, sizeof(b), "Not enough room %s: the game needs %.1f GB%s; %.1f GB is free.",
                  there_name.c_str(), double(total - done) / 1e9,
                  to_nand ? " and 2 GB stays free for the system" : "", free == UINT64_MAX ? 0.0 : double(free) / 1e9);
    *msg = b;
    return false;
  }
  std::vector<char> buf(1 << 20);
  for (const auto& [rel, n] : files) {
    const std::string out_path = partial + "/" + rel;
    if (FileBytes(out_path) == n) continue;
    SetCurrent(rel);
    fs::create_directories(fs::path(out_path).parent_path(), ec);
    FILE* in = std::fopen((from + "/" + rel).c_str(), "rb");
    FILE* out = in ? std::fopen(out_path.c_str(), "wb") : nullptr;
    bool ok = in && out;
    while (ok && !cancel_) {
      const size_t got = std::fread(buf.data(), 1, buf.size(), in);
      if (got == 0) break;
      ok = std::fwrite(buf.data(), 1, got, out) == got;
      done_bytes_ += got;
    }
    ok = ok && !std::ferror(in);
    if (in) std::fclose(in);
    if (out && std::fclose(out) != 0) ok = false;
    if (cancel_) {
      std::remove(out_path.c_str());
      *msg = "Stopped. The game still runs " + here_name + "; moving again resumes.";
      return false;
    }
    if (!ok || FileBytes(out_path) != n) {
      std::remove(out_path.c_str());
      *msg = "Couldn't copy " + rel + " " + there_name + ". The game still runs " + here_name + ".";
      return false;
    }
  }
  SetCurrent("");
  fs::rename(partial, to, ec);
  if (ec) {
    *msg = "Couldn't rename game_root.partial " + there_name + ". The game still runs " + here_name + ".";
    return false;
  }
  fs::remove_all(from, ec);
  *msg = ec ? "The game files are " + there_name + " now; deleting the copy " + here_name + " failed (" + from + ")."
            : "The game files are " + there_name + " now, and the copy " + here_name + " is deleted.";
  return true;
}

std::string Install::current() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return current_;
}
std::string Install::message() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return message_;
}
void Install::SetCurrent(const std::string& name) {
  std::lock_guard<std::mutex> lock(mutex_);
  current_ = name;
}

void Install::Run(Paths p, Source s) {
  std::string msg;
  bool ok = false;
  if (IsDir(p.nand_root))  // the game would go on using that one
    msg = "Files are in system memory: move them to the SD card first.";
  else
    ok = s.kind == Source::kImage ? FromImage(p, s, &msg) : FromFolder(p, s, &msg);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    message_ = msg;
  }
  ok_ = ok;
  finished_ = true;
}

bool Install::FromImage(const Paths& p, const Source& s, std::string* msg) {
  Disc d;
  uint64_t base = 0;
  std::vector<Entry> entries;
  if (!d.Open(s.parts, msg) || !ListDisc(d, &base, &entries, msg)) return false;
  const std::string partial = p.game_root + ".partial";
  const uint64_t free = FreeBytes(p.game_dir);
  if (free != UINT64_MAX && free < s.bytes + (64ull << 20) && !Exists(partial)) {
    char b[160];
    std::snprintf(b, sizeof(b), "Not enough room on the SD card: the game needs %.1f GB, %.1f GB is free.",
                  double(s.bytes) / 1e9, double(free) / 1e9);
    *msg = b;
    return false;
  }
  if (!ExtractAll(d, base, entries, partial, &cancel_,
                  [this](size_t n, const std::string& name) {
                    if (n == 0) SetCurrent(name);
                    done_bytes_ += n;
                  },
                  msg)) {
    if (msg->empty())
      *msg = "Stopped. Setting up again starts over.";
    return false;
  }
  if (CheckXexFile(partial + "/default.xex") != XexCheck::kGood) {
    *msg = "default.xex was written but does not read back right. Check the SD card and try again.";
    return false;
  }
  SetCurrent("");
  if (!KeepOld(p.game_root, msg)) return false;
  if (std::rename(partial.c_str(), p.game_root.c_str()) != 0) {
    *msg = "Can't rename game_root.partial to game_root: " + std::string(std::strerror(errno));
    return false;
  }
  *msg = "Done.";
  return true;
}

bool Install::FromFolder(const Paths& p, const Source& s, std::string* msg) {
  if (!KeepOld(p.game_root, msg)) return false;
  if (!s.loose) {
    if (std::rename(s.dir.c_str(), p.game_root.c_str()) != 0) {
      *msg = "Can't move the folder (" + std::string(std::strerror(errno)) + "). It must be on the SD card.";
      return false;
    }
  } else {
    // The disc's two entries only: the folder also holds the NRO, its settings and its shaders.
    std::error_code ec;
    fs::create_directories(p.game_root, ec);
    for (const char* name : {"default.xex", "TdGame"}) {
      const std::string from = Join(s.dir, name), to = p.game_root + "/" + name;
      if (Exists(from) && std::rename(from.c_str(), to.c_str()) != 0) {
        *msg = "Can't move " + std::string(name) + " into game_root: " + std::strerror(errno);
        return false;
      }
    }
  }
  *msg = CheckInstalled(p).ready() ? "The game's files are in place."
                                   : "Moved, but game_root has no TdGame folder: the disc's files are not complete.";
  return CheckInstalled(p).ready();
}

std::string ExtractImage(const std::vector<std::string>& parts, const std::string& out_dir) {
  Disc d;
  uint64_t base = 0;
  std::vector<Entry> entries;
  std::string error;
  if (!d.Open(parts, &error) || !ListDisc(d, &base, &entries, &error)) return error;
  ExtractAll(d, base, entries, out_dir, nullptr, [](size_t, const std::string&) {}, &error);
  return error;
}
