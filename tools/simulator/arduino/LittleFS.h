// The synth's flash files, in the folder /data. In the browser that is Emscripten's, which the page keeps (simulator.js).
#pragma once
#include <Arduino.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <memory>

extern uint32_t simOpens;    // files opened: quick here, but some 10 ms each on the board
extern uint32_t simWrites;   // goes up with every change, so that the page knows when to keep them
class File {
  struct Open { FILE *f = nullptr; DIR *d = nullptr; std::string path; ~Open() { if (f) fclose(f); if (d) closedir(d); } };
  std::shared_ptr<Open> o;
  static bool folder(const std::string &p) { struct stat s; return !stat(p.c_str(), &s) && S_ISDIR(s.st_mode); }
 public:
  File() {}
  File(const std::string &path, const char *mode) {
    auto n = std::make_shared<Open>();
    n->path = path;
    simOpens++;
    if (*mode == 'r' && folder(path)) n->d = opendir(path.c_str()); else n->f = fopen(path.c_str(), *mode == 'r' ? "rb" : "wb");
    if (*mode != 'r') simWrites++;
    if (n->f || n->d) o = n;
  }
  explicit operator bool() const { return (bool)o; }
  bool isDirectory() const { return o && o->d; }
  size_t size() const { struct stat s; if (o && o->f) fflush(o->f); return o && !stat(o->path.c_str(), &s) ? s.st_size : 0; }
  const char *name() const { return o ? o->path.c_str() + o->path.rfind('/') + 1 : ""; }
  size_t read(uint8_t *p, size_t n) { return o && o->f ? fread(p, 1, n, o->f) : 0; }
  size_t write(const uint8_t *p, size_t n) { return o && o->f ? fwrite(p, 1, n, o->f) : 0; }
  String readString() { std::string s(size(), 0); s.resize(read((uint8_t *)s.data(), s.size())); return String(s); }
  File openNextFile() {
    while (o && o->d) {
      const dirent *e = readdir(o->d);
      if (!e) break;
      if (e->d_name[0] != '.') return File(o->path + "/" + e->d_name, "r");
    }
    return File();
  }
  String getNextFileName(bool *folderToo) {
    while (o && o->d) {
      const dirent *e = readdir(o->d);
      if (!e) break;
      if (e->d_name[0] == '.') continue;
      const std::string p = o->path + "/" + e->d_name;
      *folderToo = folder(p);
      return String(p);
    }
    return String();
  }
  void close() { o = nullptr; }
};
struct SimFS {
  const char *root = "data";
  bool readRAW(uint8_t *, uint32_t) { return !access(root, F_OK); }
  std::string at(const String &p) { return std::string(root) + p.c_str(); }
  bool begin(bool) { ::mkdir(root, 0777); return true; }
  File open(const String &p, const char *mode = "r", bool = false) { return File(at(p), mode); }
  bool exists(const String &p) { return !access(at(p).c_str(), F_OK); }
  bool remove(const String &p) { simWrites++; return !::remove(at(p).c_str()); }
  bool rename(const String &a, const String &b) { simWrites++; return !::rename(at(a).c_str(), at(b).c_str()); }
  bool mkdir(const String &p) { return !::mkdir(at(p).c_str(), 0777); }
  size_t totalBytes() { return 0x1E0000; }   // the e-ink board's
  size_t usedBytes() { return 0; }
};
extern SimFS LittleFS;
extern SimFS SD;   // the card: in the slot if there is a folder card/
