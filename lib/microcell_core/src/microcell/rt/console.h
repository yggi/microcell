#pragma once
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>

// A device's remote control, pure: commands by name, typed on a serial console (or sent by a script, or a probe:
// probe.h), each line split into words, several to a line with ';'. "help" lists them. The device feeds it the
// characters it reads and gives it a way to print a line; every answer starts with the device's name, so a log of
// several devices still reads ("voxcell load: ...").
// Part of microcell's realtime backbone (rt/): meter, governor, parts, console, probe, report.
namespace mc::rt {

class Console {
public:
  static constexpr int MAX_WORDS = 8, MAX_COMMANDS = 40;
  static constexpr size_t LINE = 96;

  struct Args {
    int count = 0;
    const char* word[MAX_WORDS] = {};  // word[0] the command
    const char* operator[](int i) const { return i >= 0 && i < count ? word[i] : ""; }
    // word i as a whole number (false where it isn't one)
    bool num(int i, long& v) const {
      if (i <= 0 || i >= count) return false;
      char* end = nullptr;
      v = std::strtol(word[i], &end, 10);
      return end && end != word[i] && *end == '\0';
    }
    bool is(int i, const char* w) const { return i >= 0 && i < count && std::strcmp(word[i], w) == 0; }
  };
  using Run = std::function<void(const Args&)>;
  using Print = void (*)(const char* line);

  Console(const char* device, Print print) : device_(device), print_(print) {}

  // A command: its name, what it takes ("N (0-8)"; "" for nothing) and what it does, in a line
  bool add(const char* name, const char* usage, const char* help, Run run) {
    if (count_ >= MAX_COMMANDS) return false;
    commands_[count_++] = {name, usage, help, std::move(run)};
    return true;
  }

  // A character read from the console; a line runs at its end
  void feed(int c) {
    if (c == '\r' || c == '\n') {
      line_[len_] = '\0';
      len_ = 0;
      if (line_[0]) run(line_);
      return;
    }
    if (len_ < LINE - 1) line_[len_++] = static_cast<char>(c);
  }

  // A line of commands, ';' between them; false where one isn't known (said on the console)
  bool run(const char* line) {
    char buf[LINE];
    std::strncpy(buf, line, LINE - 1);
    buf[LINE - 1] = '\0';
    bool ok = true;
    for (char* part = buf; part;) {
      char* next = std::strchr(part, ';');
      if (next) *next++ = '\0';
      ok = one(part) && ok;
      part = next;
    }
    return ok;
  }

  // A line of the device's answer: "<device> " then the text
  void printf(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
    char out[320];
    const int n = std::snprintf(out, sizeof(out), "%s ", device_);
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(out + n, sizeof(out) - static_cast<size_t>(n), fmt, ap);
    va_end(ap);
    if (print_ && !quiet) print_(out);
  }
  const char* device() const { return device_; }
  // a line as it is, without the device's name (a table's rows)
  void raw(const char* line) {
    if (print_ && !quiet) print_(line);
  }

  bool quiet = false;  // nothing printed (the console's port taken for MIDI)

private:
  struct Command {
    const char *name = "", *usage = "", *help = "";
    Run run;
  };

  bool one(char* text) {
    Args a;
    for (char* p = text; *p && a.count < MAX_WORDS;) {  // (not strtok: a command may run another line)
      while (*p == ' ' || *p == '\t') *p++ = '\0';
      if (!*p) break;
      a.word[a.count++] = p;
      while (*p && *p != ' ' && *p != '\t') ++p;
    }
    if (a.count == 0) return true;
    if (std::strcmp(a.word[0], "help") == 0) {
      help();
      return true;
    }
    for (int i = 0; i < count_; ++i)
      if (std::strcmp(commands_[i].name, a.word[0]) == 0) {
        commands_[i].run(a);
        return true;
      }
    printf("doesn't know \"%s\" (help lists what it does)", a.word[0]);
    return false;
  }

  void help() {
    printf("commands:");
    for (int i = 0; i < count_; ++i) {
      char l[160];
      std::snprintf(l, sizeof(l), "  %s%s%s: %s", commands_[i].name, commands_[i].usage[0] ? " " : "", commands_[i].usage, commands_[i].help);
      raw(l);
    }
  }

  const char* device_;
  Print print_;
  Command commands_[MAX_COMMANDS];
  int count_ = 0;
  char line_[LINE] = {};
  size_t len_ = 0;
};

}  // namespace mc::rt
