// SPDX-License-Identifier: GPL-3.0-or-later

#include "io/image_io.hpp"

#include "io/ico.hpp"
#include "io/ora.hpp"
#include "io/webp.hpp"
#include "raster/transform.hpp"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>
#include <zlib.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <new>
#include <climits>
#include <csignal>
#include <cstdlib>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace lundukepaint {
namespace {

std::string lower_ext(const std::string& path) {
  auto slash = path.find_last_of("/\\");
  auto name = slash == std::string::npos ? path : path.substr(slash + 1);
  auto dot = name.find_last_of('.');
  if (dot == std::string::npos) {
    return {};
  }
  std::string ext = name.substr(dot);
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

std::string basename_no_ext(const std::string& path) {
  auto slash = path.find_last_of("/\\");
  std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
  auto dot = name.find_last_of('.');
  if (dot != std::string::npos) {
    name.resize(dot);
  }
  return name.empty() ? "Background" : name;
}

void copy_pixbuf_to_rgba(const GdkPixbuf* pixbuf, std::vector<std::uint8_t>& rgba, int width,
                         int height) {
  const int n = gdk_pixbuf_get_n_channels(pixbuf);
  const int stride = gdk_pixbuf_get_rowstride(pixbuf);
  const guint8* src = gdk_pixbuf_get_pixels(pixbuf);
  const gboolean has_alpha = gdk_pixbuf_get_has_alpha(pixbuf);
  rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
  for (int y = 0; y < height; ++y) {
    const guint8* row = src + static_cast<std::size_t>(y) * stride;
    std::uint8_t* dst = rgba.data() + static_cast<std::size_t>(y) * width * 4;
    for (int x = 0; x < width; ++x) {
      const guint8* p = row + static_cast<std::size_t>(x) * n;
      dst[0] = p[0];
      dst[1] = p[1];
      dst[2] = p[2];
      dst[3] = (has_alpha && n >= 4) ? p[3] : 255;
      dst += 4;
    }
  }
}

GdkPixbuf* pixbuf_from_rgba(const std::uint8_t* rgba, int width, int height, int stride,
                            bool flatten_white) {
  GdkPixbuf* pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, width, height);
  if (pixbuf == nullptr) {
    return nullptr;
  }
  guint8* dst = gdk_pixbuf_get_pixels(pixbuf);
  const int dst_stride = gdk_pixbuf_get_rowstride(pixbuf);
  for (int y = 0; y < height; ++y) {
    const std::uint8_t* srow = rgba + static_cast<std::size_t>(y) * stride;
    guint8* drow = dst + static_cast<std::size_t>(y) * dst_stride;
    for (int x = 0; x < width; ++x) {
      const std::uint8_t* s = srow + static_cast<std::size_t>(x) * 4;
      guint8* d = drow + static_cast<std::size_t>(x) * 4;
      if (flatten_white && s[3] != 255) {
        const int a = s[3];
        const int ia = 255 - a;
        d[0] = static_cast<guint8>((s[0] * a + 255 * ia + 127) / 255);
        d[1] = static_cast<guint8>((s[1] * a + 255 * ia + 127) / 255);
        d[2] = static_cast<guint8>((s[2] * a + 255 * ia + 127) / 255);
        d[3] = 255;
      } else {
        d[0] = s[0];
        d[1] = s[1];
        d[2] = s[2];
        d[3] = s[3];
      }
    }
  }
  return pixbuf;
}

void append_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  out.push_back(static_cast<std::uint8_t>((value >> 24) & 0xff));
  out.push_back(static_cast<std::uint8_t>((value >> 16) & 0xff));
  out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xff));
  out.push_back(static_cast<std::uint8_t>(value & 0xff));
}

void png_chunk(std::vector<std::uint8_t>& out, const char type[4], const std::uint8_t* data,
               std::size_t size) {
  append_be32(out, static_cast<std::uint32_t>(size));
  const std::size_t type_at = out.size();
  out.insert(out.end(), type, type + 4);
  if (size > 0 && data != nullptr) {
    out.insert(out.end(), data, data + size);
  }
  const uLong crc = crc32(0L, out.data() + type_at, static_cast<uInt>(4 + size));
  append_be32(out, static_cast<std::uint32_t>(crc));
}

std::string with_errno(const char* prefix) {
  const int err = errno;
  std::string out = prefix != nullptr ? prefix : "Save failed";
  if (err != 0) {
    const char* text = g_strerror(err);
    if (text != nullptr && text[0] != '\0') {
      out += ": ";
      out += text;
    }
  }
  return out;
}

bool write_all_fd(int fd, const void* data, std::size_t size) {
  const char* bytes = static_cast<const char*>(data);
  std::size_t off = 0;
  while (off < size) {
    const ssize_t wrote = ::write(fd, bytes + off, size - off);
    if (wrote < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    off += static_cast<std::size_t>(wrote);
  }
  return true;
}

}  // namespace

std::string replace_path_extension(const std::string& path, const std::string& extension) {
  std::string ext = extension;
  if (ext.empty()) {
    ext = ".png";
  } else if (ext[0] != '.') {
    ext.insert(ext.begin(), '.');
  }
  const auto slash = path.find_last_of("/\\");
  const std::string dir = slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
  std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
  const auto dot = name.find_last_of('.');
  if (dot != std::string::npos && dot != 0) {
    name.resize(dot);
  }
  return dir + name + ext;
}

bool png_header_size_ok(const std::uint8_t* data, std::size_t size) {
  // Refuse decode bombs before decoding: width/height live in IHDR (bytes 16-23).
  static const std::uint8_t kSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  if (data == nullptr || size < 24 || std::memcmp(data, kSig, 8) != 0 ||
      std::memcmp(data + 12, "IHDR", 4) != 0) {
    return true;  // not a recognisable PNG header; the decoder reports the error
  }
  auto be32 = [&](std::size_t o) {
    return (static_cast<std::uint32_t>(data[o]) << 24) | (static_cast<std::uint32_t>(data[o + 1]) << 16) |
           (static_cast<std::uint32_t>(data[o + 2]) << 8) | static_cast<std::uint32_t>(data[o + 3]);
  };
  const std::uint32_t w = be32(16);
  const std::uint32_t h = be32(20);
  return w <= static_cast<std::uint32_t>(kHardMaxSide) && h <= static_cast<std::uint32_t>(kHardMaxSide);
}

bool file_header_size_ok(const std::string& path) {
  std::uint8_t head[24] = {};
  FILE* f = std::fopen(path.c_str(), "rb");
  if (f == nullptr) {
    return true;
  }
  const std::size_t n = std::fread(head, 1, sizeof(head), f);
  std::fclose(f);
  return png_header_size_ok(head, n);
}

bool image_has_multiple_frames(const std::string& path) {
  {
    int info_w = 0;
    int info_h = 0;
    if (!file_header_size_ok(path) ||
        (gdk_pixbuf_get_file_info(path.c_str(), &info_w, &info_h) != nullptr &&
         (info_w > kHardMaxSide || info_h > kHardMaxSide))) {
      return false;  // too large to open; never decode a bomb just to count frames
    }
  }
  GError* error = nullptr;
  GdkPixbufAnimation* anim = gdk_pixbuf_animation_new_from_file(path.c_str(), &error);
  if (anim == nullptr) {
    if (error != nullptr) {
      g_error_free(error);
    }
    return false;
  }
  const bool multi = gdk_pixbuf_animation_is_static_image(anim) == FALSE;
  g_object_unref(anim);
  return multi;
}

bool is_stale_save_temp_name(const std::string& name, const std::string& base, pid_t* pid_out) {
  // ".<base>.tmp.<pid>.<16 hex>" exactly, as atomic_create names them.
  const std::string prefix = "." + base + ".tmp.";
  if (name.size() <= prefix.size() || name.compare(0, prefix.size(), prefix) != 0) {
    return false;
  }
  std::size_t i = prefix.size();
  std::size_t digits = 0;
  long long pid = 0;
  while (i < name.size() && name[i] >= '0' && name[i] <= '9') {
    pid = pid * 10 + (name[i] - '0');
    if (pid > INT_MAX) {
      return false;
    }
    ++i;
    ++digits;
  }
  if (digits == 0 || pid <= 0 || i >= name.size() || name[i] != '.') {
    return false;
  }
  ++i;
  if (name.size() - i != 16) {
    return false;
  }
  for (; i < name.size(); ++i) {
    if (!std::isxdigit(static_cast<unsigned char>(name[i])) ||
        std::isupper(static_cast<unsigned char>(name[i]))) {
      return false;
    }
  }
  if (pid_out != nullptr) {
    *pid_out = static_cast<pid_t>(pid);
  }
  return true;
}

int remove_stale_save_temps(const std::string& dir, const std::string& base, int min_age_seconds) {
  // A crash between create and rename leaves the temp behind. Remove this
  // base name's temps whose writer is gone: our own regular files, not this
  // process, the PID no longer running, and untouched for min_age_seconds
  // (so a save in progress on another host sharing the folder is left alone).
  const int dfd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (dfd < 0) {
    return 0;
  }
  DIR* d = ::fdopendir(dfd);
  if (d == nullptr) {
    ::close(dfd);
    return 0;
  }
  int removed = 0;
  const time_t now = std::time(nullptr);
  while (dirent* ent = ::readdir(d)) {
    const std::string name = ent->d_name;
    pid_t pid = 0;
    if (!is_stale_save_temp_name(name, base, &pid) || pid == ::getpid()) {
      continue;
    }
    if (::kill(pid, 0) == 0 || errno != ESRCH) {
      continue;  // still running (or not ours to judge)
    }
    struct stat st;
    if (::fstatat(dfd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISREG(st.st_mode) ||
        st.st_uid != ::geteuid()) {
      continue;
    }
    if (now - st.st_mtime < min_age_seconds) {
      continue;
    }
    if (::unlinkat(dfd, name.c_str(), 0) == 0) {
      ++removed;
    }
  }
  ::closedir(d);
  return removed;
}

bool resolve_save_target(const std::string& path, std::string& target, std::string& error) {
  target = path;
  struct stat st;
  if (lstat(path.c_str(), &st) != 0) {
    return true;  // new file
  }
  if (S_ISLNK(st.st_mode)) {
    // Round 15 P-1: save through the link. The atomic replace happens next
    // to the real file, so the link itself stays a link.
    char* real = ::realpath(path.c_str(), nullptr);
    if (real == nullptr) {
      const int err = errno;
      error = "The link \u201c" + path + "\u201d points to a file that cannot be reached (" +
              g_strerror(err) + "). Use Save As to choose another location.";
      return false;
    }
    target = real;
    std::free(real);
    if (lstat(target.c_str(), &st) != 0) {
      error = with_errno("Could not check the linked file");
      return false;
    }
  }
  if (!S_ISREG(st.st_mode)) {
    error = "Destination is not a regular file";
    return false;
  }
  return true;
}

bool atomic_create(const std::string& requested_path, AtomicFile& out, std::string& error) {
  out = {};
  if (requested_path.empty()) {
    error = "No path";
    return false;
  }
  std::string path;
  if (!resolve_save_target(requested_path, path, error)) {
    return false;
  }
  struct stat st;
  const auto slash = path.find_last_of('/');
  const std::string dir = slash == std::string::npos ? std::string(".") : path.substr(0, slash);
  const std::string base = slash == std::string::npos ? path : path.substr(slash + 1);
  remove_stale_save_temps(dir, base, kStaleSaveTempSeconds);
  unsigned char rnd[8] = {};
  const int urandom = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
  if (urandom >= 0) {
    const ssize_t got = ::read(urandom, rnd, sizeof(rnd));
    ::close(urandom);
    if (got != static_cast<ssize_t>(sizeof(rnd))) {
      const unsigned mix = static_cast<unsigned>(::getpid());
      std::memcpy(rnd, &mix, sizeof(mix));
    }
  }
  char suffix[40];
  std::snprintf(suffix, sizeof(suffix), ".%d.%02x%02x%02x%02x%02x%02x%02x%02x", ::getpid(), rnd[0],
                rnd[1], rnd[2], rnd[3], rnd[4], rnd[5], rnd[6], rnd[7]);
  out.dest_path = path;
  out.tmp_path = dir + "/." + base + ".tmp" + suffix;
  // A new file is created with 0666 so the process umask applies (0644 when
  // umask is 022). Replacing an existing file keeps that file's permission
  // bits; the temp inode is private until fchmod copies them across.
  const bool replacing = lstat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
  if (replacing && ((st.st_mode & 0222) == 0 || ::access(path.c_str(), W_OK) != 0)) {
    if ((st.st_mode & 0222) == 0) {
      errno = EACCES;
    }
    error = with_errno("Destination file is read-only");
    return false;
  }
  const mode_t create_mode = replacing ? static_cast<mode_t>(0600) : static_cast<mode_t>(0666);
  out.fd = ::open(out.tmp_path.c_str(), O_CREAT | O_EXCL | O_NOFOLLOW | O_WRONLY | O_CLOEXEC,
                  create_mode);
  if (out.fd < 0) {
    error = with_errno("Could not create a temporary file");
    out.tmp_path.clear();
    return false;
  }
  if (replacing) {
    // Best effort. A process that does not own the file, or may not take the
    // group, still writes the bytes and keeps the permission bits below.
    if (::fchown(out.fd, st.st_uid, st.st_gid) != 0) {
      // Leave the temp file owned by this process. fchmod still runs.
    }
    if (::fchmod(out.fd, st.st_mode & 0777) != 0) {
      error = with_errno("Could not preserve file permissions");
      atomic_abort(out);
      return false;
    }
  }
  return true;
}

bool atomic_commit(AtomicFile& file, std::string& error) {
  if (file.fd < 0) {
    error = "No temporary file";
    return false;
  }
  if (::fsync(file.fd) != 0) {
    error = with_errno("Could not flush the temporary file");
    atomic_abort(file);
    return false;
  }
  if (::close(file.fd) != 0) {
    file.fd = -1;
    error = with_errno("Could not close the temporary file");
    if (!file.tmp_path.empty()) {
      ::unlink(file.tmp_path.c_str());
      file.tmp_path.clear();
    }
    return false;
  }
  file.fd = -1;
  if (::rename(file.tmp_path.c_str(), file.dest_path.c_str()) != 0) {
    error = with_errno("Could not replace the destination file");
    ::unlink(file.tmp_path.c_str());
    file.tmp_path.clear();
    return false;
  }
  file.tmp_path.clear();
  return true;
}

void atomic_abort(AtomicFile& file) {
  if (file.fd >= 0) {
    ::close(file.fd);
    file.fd = -1;
  }
  if (!file.tmp_path.empty()) {
    ::unlink(file.tmp_path.c_str());
    file.tmp_path.clear();
  }
}

ImageFormat format_from_path(const std::string& path) {
  const std::string ext = lower_ext(path);
  if (ext == ".png") {
    return ImageFormat::Png;
  }
  if (ext == ".jpg" || ext == ".jpeg") {
    return ImageFormat::Jpeg;
  }
  if (ext == ".bmp") {
    return ImageFormat::Bmp;
  }
  if (ext == ".ora") {
    return ImageFormat::Ora;
  }
  if (ext == ".gif") {
    return ImageFormat::Gif;
  }
  if (ext == ".webp") {
    return ImageFormat::Webp;
  }
  if (ext == ".ico") {
    return ImageFormat::Ico;
  }
  return ImageFormat::Unknown;
}

std::string format_extension(ImageFormat format) {
  switch (format) {
    case ImageFormat::Png:
      return ".png";
    case ImageFormat::Jpeg:
      return ".jpg";
    case ImageFormat::Bmp:
      return ".bmp";
    case ImageFormat::Ora:
      return ".ora";
    case ImageFormat::Gif:
      return ".gif";
    case ImageFormat::Webp:
      return ".webp";
    case ImageFormat::Ico:
      return ".ico";
    default:
      return ".png";
  }
}

namespace {
int g_flat_decodes = 0;
}  // namespace

int flat_image_decode_count() {
  return g_flat_decodes;
}

namespace {

// Largest .webp/.ico file read fully into memory. 16384x16384 RGBA is 1 GiB
// decoded, so 512 MiB leaves room for poorly compressed but legitimate files
// while still bounding a runaway read.
constexpr std::uint64_t kMaxFlatFileBytes = 512ull * 1024ull * 1024ull;

// Open `path` for reading without blocking on FIFOs and require a regular file.
// On success returns the fd and fills `file_size`; on failure sets `error`.
int open_regular_file(const std::string& path, std::uint64_t& file_size, std::string& error) {
  file_size = 0;
  const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) {
    error = with_errno("Could not open image");
    return -1;
  }
  struct stat st {};
  if (::fstat(fd, &st) != 0) {
    error = with_errno("Could not read image");
    ::close(fd);
    return -1;
  }
  if (!S_ISREG(st.st_mode)) {
    error = "Not a regular file";
    ::close(fd);
    return -1;
  }
  file_size = st.st_size > 0 ? static_cast<std::uint64_t>(st.st_size) : 0;
  return fd;
}

bool read_all_fd(int fd, std::vector<std::uint8_t>& out, std::uint64_t limit, std::string& error) {
  std::uint8_t buf[65536];
  while (true) {
    const ssize_t n = ::read(fd, buf, sizeof(buf));
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      error = with_errno("Could not read image");
      out.clear();
      return false;
    }
    if (n == 0) {
      return true;
    }
    if (out.size() + static_cast<std::size_t>(n) > limit) {
      error = "Image file is too large to open";
      out.clear();
      return false;
    }
    out.insert(out.end(), buf, buf + n);
  }
}

bool read_file_bytes(const std::string& path, std::vector<std::uint8_t>& out, std::string& error) {
  out.clear();
  std::uint64_t file_size = 0;
  const int fd = open_regular_file(path, file_size, error);
  if (fd < 0) {
    return false;
  }
  if (file_size > kMaxFlatFileBytes) {
    error = "Image file is too large to open";
    ::close(fd);
    return false;
  }
  if (file_size > 0) {
    out.reserve(static_cast<std::size_t>(file_size));
  }
  const bool ok = read_all_fd(fd, out, kMaxFlatFileBytes, error);
  ::close(fd);
  return ok;
}

// Read at most `max_bytes` from the start of a regular file. `file_size`
// receives the full length so callers can validate offsets beyond the prefix.
bool read_file_prefix(const std::string& path, std::size_t max_bytes,
                      std::vector<std::uint8_t>& out, std::uint64_t& file_size,
                      std::string& error) {
  out.clear();
  const int fd = open_regular_file(path, file_size, error);
  if (fd < 0) {
    return false;
  }
  const std::uint64_t want =
      file_size < max_bytes ? file_size : static_cast<std::uint64_t>(max_bytes);
  out.resize(static_cast<std::size_t>(want));
  std::size_t got = 0;
  while (got < out.size()) {
    const ssize_t n = ::read(fd, out.data() + got, out.size() - got);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      error = with_errno("Could not read image");
      ::close(fd);
      out.clear();
      return false;
    }
    if (n == 0) {
      break;
    }
    got += static_cast<std::size_t>(n);
  }
  ::close(fd);
  out.resize(got);
  return true;
}

bool sniff_webp_header(const std::uint8_t* head, std::size_t n) {
  return n >= 12 && std::memcmp(head, "RIFF", 4) == 0 && std::memcmp(head + 8, "WEBP", 4) == 0;
}

bool sniff_ico_header(const std::uint8_t* head, std::size_t n) {
  return n >= 6 && head[0] == 0 && head[1] == 0 && head[2] == 1 && head[3] == 0 &&
         (head[4] != 0 || head[5] != 0);
}

// Content that GdkPixbuf recognises on its own. Used so a misnamed file (for
// example a PNG saved as ".webp") is decoded by its content, not its extension.
bool sniff_pixbuf_format(const std::uint8_t* h, std::size_t n) {
  if (n >= 8 && std::memcmp(h, "\x89PNG\r\n\x1a\n", 8) == 0) {
    return true;
  }
  if (n >= 3 && h[0] == 0xff && h[1] == 0xd8 && h[2] == 0xff) {
    return true;  // JPEG
  }
  if (n >= 6 && (std::memcmp(h, "GIF87a", 6) == 0 || std::memcmp(h, "GIF89a", 6) == 0)) {
    return true;
  }
  if (n >= 2 && h[0] == 'B' && h[1] == 'M') {
    return true;  // BMP
  }
  if (n >= 4 && (std::memcmp(h, "II*\0", 4) == 0 || std::memcmp(h, "MM\0*", 4) == 0)) {
    return true;  // TIFF
  }
  return false;
}

enum class FlatKind { Webp, Ico, Other };

// Decide by magic bytes first; only fall back to the extension when the content
// is not recognisably another supported format. Shared by the header probe and
// the loader so both treat misnamed files identically.
FlatKind flat_kind_for(const std::string& path, const std::uint8_t* head, std::size_t n) {
  if (sniff_webp_header(head, n)) {
    return FlatKind::Webp;
  }
  if (sniff_ico_header(head, n)) {
    return FlatKind::Ico;
  }
  if (sniff_pixbuf_format(head, n)) {
    return FlatKind::Other;
  }
  const ImageFormat fmt = format_from_path(path);
  if (fmt == ImageFormat::Webp) {
    return FlatKind::Webp;
  }
  if (fmt == ImageFormat::Ico) {
    return FlatKind::Ico;
  }
  return FlatKind::Other;
}

// WebP dimensions live in the first chunk header (at most 30 bytes in).
constexpr std::size_t kWebpHeaderProbeBytes = 64;
// ICO: 6-byte header + 16 bytes per directory entry, at most 65535 entries.
constexpr std::size_t kIcoDirectoryProbeBytes = 6u + 65535u * 16u;

}  // namespace

bool flat_image_header_size(const std::string& path, int& width, int& height) {
  width = 0;
  height = 0;
  std::vector<std::uint8_t> head;
  {
    std::uint64_t file_size = 0;
    std::string err;
    read_file_prefix(path, 64, head, file_size, err);
  }
  const std::size_t head_n = head.size();
  const FlatKind kind = flat_kind_for(path, head.data(), head_n);
  if (kind == FlatKind::Webp) {
    std::vector<std::uint8_t> bytes;
    std::uint64_t file_size = 0;
    std::string err;
    if (read_file_prefix(path, kWebpHeaderProbeBytes, bytes, file_size, err) &&
        webp_header_size(bytes.data(), bytes.size(), width, height)) {
      return true;
    }
  } else if (kind == FlatKind::Ico) {
    std::vector<std::uint8_t> bytes;
    std::uint64_t file_size = 0;
    std::string err;
    if (read_file_prefix(path, kIcoDirectoryProbeBytes, bytes, file_size, err) &&
        ico_header_size_prefix(bytes.data(), bytes.size(), file_size, width, height)) {
      return true;
    }
  }
  // GdkPixbuf opens the path with a blocking fopen(); never hand it a FIFO,
  // device, or directory.
  struct stat st {};
  if (::stat(path.c_str(), &st) == 0 && !S_ISREG(st.st_mode)) {
    return false;
  }
  int w = 0;
  int h = 0;
  if (gdk_pixbuf_get_file_info(path.c_str(), &w, &h) == nullptr || w < 1 || h < 1) {
    return false;
  }
  width = w;
  height = h;
  return true;
}

LoadedImage load_flat_image(const std::string& path) {
  LoadedImage out;
  std::vector<std::uint8_t> head;
  {
    std::uint64_t file_size = 0;
    std::string err;
    read_file_prefix(path, 64, head, file_size, err);
  }
  const FlatKind kind = flat_kind_for(path, head.data(), head.size());
  if (kind == FlatKind::Webp) {
    ++g_flat_decodes;
    std::vector<std::uint8_t> bytes;
    if (!read_file_bytes(path, bytes, out.error)) {
      return out;
    }
    if (!decode_webp_memory(bytes.data(), bytes.size(), out.rgba, out.width, out.height,
                            out.error)) {
      return out;
    }
    out.layer_name = basename_no_ext(path);
    return out;
  }
  if (kind == FlatKind::Ico) {
    ++g_flat_decodes;
    std::vector<std::uint8_t> bytes;
    if (!read_file_bytes(path, bytes, out.error)) {
      return out;
    }
    if (!decode_ico_memory(bytes.data(), bytes.size(), out.rgba, out.width, out.height,
                           out.error)) {
      return out;
    }
    out.layer_name = basename_no_ext(path);
    return out;
  }
  {
    // Refuse decode bombs from the header before allocating the pixels.
    int info_w = 0;
    int info_h = 0;
    if (!file_header_size_ok(path) ||
        (gdk_pixbuf_get_file_info(path.c_str(), &info_w, &info_h) != nullptr &&
         (info_w > kHardMaxSide || info_h > kHardMaxSide))) {
      out.error = "Image is larger than 16384 on a side";
      return out;
    }
  }
  ++g_flat_decodes;
  GError* error = nullptr;
  GdkPixbufAnimation* anim = gdk_pixbuf_animation_new_from_file(path.c_str(), &error);
  if (anim == nullptr) {
    out.error = error != nullptr ? error->message : "Could not open image";
    if (error != nullptr) {
      g_error_free(error);
    }
    return out;
  }
  out.animated = gdk_pixbuf_animation_is_static_image(anim) == FALSE;
  GdkPixbuf* pixbuf = gdk_pixbuf_animation_get_static_image(anim);
  if (pixbuf == nullptr) {
    out.error = "Could not read the first frame";
    g_object_unref(anim);
    return out;
  }
  g_object_ref(pixbuf);
  g_object_unref(anim);
  out.width = gdk_pixbuf_get_width(pixbuf);
  out.height = gdk_pixbuf_get_height(pixbuf);
  if (out.width > kHardMaxSide || out.height > kHardMaxSide) {
    out.error = "Image is larger than 16384 on a side";
    g_object_unref(pixbuf);
    return out;
  }
  copy_pixbuf_to_rgba(pixbuf, out.rgba, out.width, out.height);
  out.layer_name = basename_no_ext(path);
  g_object_unref(pixbuf);
  return out;
}

bool save_flat_image(const std::string& path, ImageFormat format, const std::uint8_t* rgba,
                     int width, int height, int stride, int jpeg_quality, std::string& error,
                     const GifProgress& gif_progress, bool webp_lossless, int webp_quality,
                     const int* ico_sizes, int ico_count) {
  if (rgba == nullptr || width < 1 || height < 1) {
    error = "Nothing to save";
    return false;
  }
  std::vector<std::uint8_t> encoded;
  if (format == ImageFormat::Gif) {
    if (!encode_gif_memory(rgba, width, height, stride, encoded, error, gif_progress)) {
      return false;
    }
  } else if (format == ImageFormat::Webp) {
    if (!encode_webp_memory(rgba, width, height, stride, webp_lossless, webp_quality, encoded,
                            error)) {
      return false;
    }
  } else if (format == ImageFormat::Ico) {
    const int fallback[] = {16, 32, 48, 64, 128, 256};
    const int* sizes = ico_sizes != nullptr && ico_count > 0 ? ico_sizes : fallback;
    const int count = ico_sizes != nullptr && ico_count > 0 ? ico_count : 6;
    if (!encode_ico_memory(rgba, width, height, stride, sizes, count, encoded, error)) {
      return false;
    }
  } else if (format == ImageFormat::Png || format == ImageFormat::Ora || format == ImageFormat::Unknown) {
    if (format != ImageFormat::Png) {
      error = "Unsupported flat image format";
      return false;
    }
    if (!encode_png_memory(rgba, width, height, stride, encoded, error)) {
      return false;
    }
  } else {
    const bool flatten = format == ImageFormat::Jpeg || format == ImageFormat::Bmp;
    GdkPixbuf* pixbuf = pixbuf_from_rgba(rgba, width, height, stride, flatten);
    if (pixbuf == nullptr) {
      error = "Could not allocate image buffer";
      return false;
    }
    gchar* buf = nullptr;
    gsize size = 0;
    GError* gerror = nullptr;
    gboolean ok = FALSE;
    if (format == ImageFormat::Jpeg) {
      if (jpeg_quality < 1) {
        jpeg_quality = 1;
      }
      if (jpeg_quality > 100) {
        jpeg_quality = 100;
      }
      char quality[8];
      std::snprintf(quality, sizeof(quality), "%d", jpeg_quality);
      ok = gdk_pixbuf_save_to_buffer(pixbuf, &buf, &size, "jpeg", &gerror, "quality", quality, nullptr);
    } else {
      ok = gdk_pixbuf_save_to_buffer(pixbuf, &buf, &size, "bmp", &gerror, nullptr);
    }
    g_object_unref(pixbuf);
    if (!ok || buf == nullptr) {
      error = gerror != nullptr ? gerror->message : "Save failed";
      if (gerror != nullptr) {
        g_error_free(gerror);
      }
      g_free(buf);
      return false;
    }
    encoded.assign(reinterpret_cast<std::uint8_t*>(buf), reinterpret_cast<std::uint8_t*>(buf) + size);
    g_free(buf);
  }

  AtomicFile file;
  if (!atomic_create(path, file, error)) {
    return false;
  }
  if (!write_all_fd(file.fd, encoded.data(), encoded.size())) {
    error = with_errno("Could not write the temporary file");
    atomic_abort(file);
    return false;
  }
  return atomic_commit(file, error);
}

bool encode_png_memory(const std::uint8_t* rgba, int width, int height, int stride,
                       std::vector<std::uint8_t>& out, std::string& error) {
  out.clear();
  if (rgba == nullptr || width < 1 || height < 1 || stride < width * 4) {
    error = "Could not allocate PNG buffer";
    return false;
  }
  std::vector<std::uint8_t> raw(static_cast<std::size_t>(height) *
                                (static_cast<std::size_t>(width) * 4 + 1));
  for (int y = 0; y < height; ++y) {
    std::uint8_t* row = raw.data() + static_cast<std::size_t>(y) * (static_cast<std::size_t>(width) * 4 + 1);
    row[0] = 0;
    std::memcpy(row + 1, rgba + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride),
                static_cast<std::size_t>(width) * 4);
  }
  uLongf bound = compressBound(static_cast<uLong>(raw.size()));
  std::vector<std::uint8_t> compressed(bound);
  const int z = compress2(compressed.data(), &bound, raw.data(), static_cast<uLong>(raw.size()),
                          Z_DEFAULT_COMPRESSION);
  if (z != Z_OK) {
    error = "PNG encode failed";
    return false;
  }
  compressed.resize(bound);

  std::uint8_t ihdr[13];
  ihdr[0] = static_cast<std::uint8_t>((static_cast<unsigned>(width) >> 24) & 0xff);
  ihdr[1] = static_cast<std::uint8_t>((static_cast<unsigned>(width) >> 16) & 0xff);
  ihdr[2] = static_cast<std::uint8_t>((static_cast<unsigned>(width) >> 8) & 0xff);
  ihdr[3] = static_cast<std::uint8_t>(static_cast<unsigned>(width) & 0xff);
  ihdr[4] = static_cast<std::uint8_t>((static_cast<unsigned>(height) >> 24) & 0xff);
  ihdr[5] = static_cast<std::uint8_t>((static_cast<unsigned>(height) >> 16) & 0xff);
  ihdr[6] = static_cast<std::uint8_t>((static_cast<unsigned>(height) >> 8) & 0xff);
  ihdr[7] = static_cast<std::uint8_t>(static_cast<unsigned>(height) & 0xff);
  ihdr[8] = 8;
  ihdr[9] = 6;
  ihdr[10] = 0;
  ihdr[11] = 0;
  ihdr[12] = 0;

  static const std::uint8_t kSignature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  out.assign(kSignature, kSignature + 8);
  png_chunk(out, "IHDR", ihdr, sizeof(ihdr));
  png_chunk(out, "IDAT", compressed.data(), compressed.size());
  png_chunk(out, "IEND", nullptr, 0);
  return true;
}

bool decode_png_memory(const std::uint8_t* data, std::size_t size, LoadedImage& out) {
  out = {};
  if (data == nullptr || size == 0) {
    out.error = "Empty PNG";
    return false;
  }
  if (!png_header_size_ok(data, size)) {
    out.error = "Image is larger than 16384 on a side";
    return false;
  }
  GError* error = nullptr;
  GdkPixbufLoader* loader = gdk_pixbuf_loader_new_with_type("png", &error);
  if (loader == nullptr) {
    out.error = error != nullptr ? error->message : "PNG loader failed";
    if (error != nullptr) {
      g_error_free(error);
    }
    return false;
  }
  if (!gdk_pixbuf_loader_write(loader, data, size, &error)) {
    out.error = error != nullptr ? error->message : "Truncated or corrupt PNG";
    if (error != nullptr) {
      g_error_free(error);
    }
    gdk_pixbuf_loader_close(loader, nullptr);
    g_object_unref(loader);
    return false;
  }
  if (!gdk_pixbuf_loader_close(loader, &error)) {
    out.error = error != nullptr ? error->message : "Truncated or corrupt PNG";
    if (error != nullptr) {
      g_error_free(error);
    }
    g_object_unref(loader);
    return false;
  }
  GdkPixbuf* pixbuf = gdk_pixbuf_loader_get_pixbuf(loader);
  if (pixbuf == nullptr) {
    out.error = "PNG contained no image";
    g_object_unref(loader);
    return false;
  }
  g_object_ref(pixbuf);
  g_object_unref(loader);
  out.width = gdk_pixbuf_get_width(pixbuf);
  out.height = gdk_pixbuf_get_height(pixbuf);
  if (out.width > kHardMaxSide || out.height > kHardMaxSide) {
    out.error = "Image is larger than 16384 on a side";
    g_object_unref(pixbuf);
    return false;
  }
  copy_pixbuf_to_rgba(pixbuf, out.rgba, out.width, out.height);
  g_object_unref(pixbuf);
  return out.ok();
}

namespace {

GdkPixbufLoader* new_loader_for(const std::string& mime_type) {
  GdkPixbufLoader* loader = nullptr;
  if (!mime_type.empty()) {
    loader = gdk_pixbuf_loader_new_with_mime_type(mime_type.c_str(), nullptr);
  }
  return loader != nullptr ? loader : gdk_pixbuf_loader_new();
}

void on_size_prepared(GdkPixbufLoader* loader, int width, int height, gpointer user) {
  int* dims = static_cast<int*>(user);
  dims[0] = width;
  dims[1] = height;
  // Same trick as gdk_pixbuf_get_file_info: a zero target size makes the
  // loader stop before it allocates the pixel buffer.
  gdk_pixbuf_loader_set_size(loader, 0, 0);
}

}  // namespace

bool encoded_image_size(const std::uint8_t* data, std::size_t size, const std::string& mime_type,
                        int& width, int& height) {
  width = 0;
  height = 0;
  if (data == nullptr || size == 0) {
    return false;
  }
  GdkPixbufLoader* loader = new_loader_for(mime_type);
  int dims[2] = {0, 0};
  g_signal_connect(loader, "size-prepared", G_CALLBACK(on_size_prepared), dims);
  // Feed small pieces and stop as soon as the header has given the size.
  constexpr std::size_t kChunk = 512;
  for (std::size_t off = 0; off < size && dims[0] == 0; off += kChunk) {
    const std::size_t n = std::min(kChunk, size - off);
    if (!gdk_pixbuf_loader_write(loader, data + off, n, nullptr)) {
      break;
    }
  }
  gdk_pixbuf_loader_close(loader, nullptr);
  g_object_unref(loader);
  if (dims[0] < 1 || dims[1] < 1) {
    return false;
  }
  width = dims[0];
  height = dims[1];
  return true;
}

bool decode_encoded_image(const std::uint8_t* data, std::size_t size, const std::string& mime_type,
                          LoadedImage& out, bool& out_of_memory) {
  out = {};
  out_of_memory = false;
  if (data == nullptr || size == 0) {
    out.error = "Clipboard has no image";
    return false;
  }
  GdkPixbufLoader* loader = new_loader_for(mime_type);
  GError* error = nullptr;
  bool ok = gdk_pixbuf_loader_write(loader, data, size, &error) != FALSE;
  if (!ok) {
    gdk_pixbuf_loader_close(loader, nullptr);
  } else {
    ok = gdk_pixbuf_loader_close(loader, &error) != FALSE;
  }
  if (!ok) {
    if (error != nullptr && error->domain == GDK_PIXBUF_ERROR &&
        error->code == GDK_PIXBUF_ERROR_INSUFFICIENT_MEMORY) {
      out_of_memory = true;
    }
    out.error = error != nullptr ? error->message : "Clipboard image could not be read";
    if (error != nullptr) {
      g_error_free(error);
    }
    g_object_unref(loader);
    return false;
  }
  GdkPixbuf* pixbuf = gdk_pixbuf_loader_get_pixbuf(loader);
  if (pixbuf == nullptr) {
    // A loader that saw a size but produced no buffer could not allocate it.
    out_of_memory = true;
    out.error = "Not enough memory";
    g_object_unref(loader);
    return false;
  }
  g_object_ref(pixbuf);
  g_object_unref(loader);
  out.width = gdk_pixbuf_get_width(pixbuf);
  out.height = gdk_pixbuf_get_height(pixbuf);
  if (out.width > kHardMaxSide || out.height > kHardMaxSide) {
    out.error = "Image is larger than 16384 on a side";
    g_object_unref(pixbuf);
    return false;
  }
  try {
    copy_pixbuf_to_rgba(pixbuf, out.rgba, out.width, out.height);
  } catch (const std::bad_alloc&) {
    g_object_unref(pixbuf);
    out = {};
    out_of_memory = true;
    out.error = "Not enough memory";
    return false;
  }
  g_object_unref(pixbuf);
  return out.ok();
}

namespace {

void fit_preview(LoadedImage& image, int max_edge) {
  if (max_edge < 1 || (image.width <= max_edge && image.height <= max_edge)) {
    return;
  }
  const double scale = std::min(static_cast<double>(max_edge) / image.width,
                                 static_cast<double>(max_edge) / image.height);
  const int nw = std::max(1, static_cast<int>(std::lround(image.width * scale)));
  const int nh = std::max(1, static_cast<int>(std::lround(image.height * scale)));
  std::vector<std::uint8_t> dest(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh) * 4);
  scale_bilinear(image.rgba.data(), image.width, image.height, image.width * 4, dest.data(), nw, nh,
                 nw * 4);
  image.rgba = std::move(dest);
  image.width = nw;
  image.height = nh;
}

bool preview_from_pixbuf(GdkPixbuf* pixbuf, int max_edge, LoadedImage& out) {
  if (pixbuf == nullptr) {
    return false;
  }
  out.width = gdk_pixbuf_get_width(pixbuf);
  out.height = gdk_pixbuf_get_height(pixbuf);
  if (out.width < 1 || out.height < 1) {
    g_object_unref(pixbuf);
    out = {};
    out.error = "Empty image";
    return false;
  }
  copy_pixbuf_to_rgba(pixbuf, out.rgba, out.width, out.height);
  g_object_unref(pixbuf);
  fit_preview(out, max_edge);
  return out.ok();
}

}  // namespace

bool load_image_preview(const std::string& path, int max_edge, LoadedImage& out) {
  out = {};
  if (path.empty()) {
    out.error = "No file";
    return false;
  }
  const ImageFormat format = format_from_path(path);
  if (format == ImageFormat::Ora) {
    std::vector<std::uint8_t> png;
    if (!load_ora_preview_png(path, png) || !decode_png_memory(png.data(), png.size(), out)) {
      out = {};
      out.error = "Unreadable OpenRaster preview";
      return false;
    }
    fit_preview(out, max_edge);
    return out.ok();
  }
  if (format != ImageFormat::Png && format != ImageFormat::Jpeg && format != ImageFormat::Bmp &&
      format != ImageFormat::Gif) {
    out.error = "Not an image";
    return false;
  }
  int info_w = 0;
  int info_h = 0;
  if (gdk_pixbuf_get_file_info(path.c_str(), &info_w, &info_h) == nullptr || info_w < 1 ||
      info_h < 1) {
    out.error = "Unreadable image";
    return false;
  }
  int target_w = info_w;
  int target_h = info_h;
  if (max_edge > 0 && (info_w > max_edge || info_h > max_edge)) {
    const double scale = std::min(static_cast<double>(max_edge) / info_w,
                                   static_cast<double>(max_edge) / info_h);
    target_w = std::max(1, static_cast<int>(std::lround(info_w * scale)));
    target_h = std::max(1, static_cast<int>(std::lround(info_h * scale)));
  }
  GError* error = nullptr;
  GdkPixbuf* pixbuf =
      gdk_pixbuf_new_from_file_at_scale(path.c_str(), target_w, target_h, TRUE, &error);
  if (pixbuf == nullptr) {
    out.error = error != nullptr ? error->message : "Unreadable image";
    if (error != nullptr) {
      g_error_free(error);
    }
    return false;
  }
  return preview_from_pixbuf(pixbuf, max_edge, out);
}

}  // namespace lundukepaint
