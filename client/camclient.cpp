// Client for ChickenCam. It connects to the image port and the control port.
// It needs only the C++ library and POSIX sockets. ffplay shows the images.

#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr size_t MAX_FRAME = 4 * 1024 * 1024;

struct Options {
  std::string host;
  std::string controlPort = "80";
  std::string streamPort = "81";
  std::string saveDirectory;
  int seconds = 0;  // 0: until the stream ends
};

// A TCP connection with a read buffer.
class Connection {
 public:
  Connection(const std::string &host, const std::string &port) {
    addrinfo hints = {};
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *list = nullptr;
    const int rc = getaddrinfo(host.c_str(), port.c_str(), &hints, &list);
    if (rc != 0) throw std::runtime_error(host + ": " + gai_strerror(rc));
    int error = 0;
    for (addrinfo *a = list; a != nullptr && socket_ < 0; a = a->ai_next) {
      const int s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
      if (s < 0) {
        error = errno;
        continue;
      }
      // On Linux, the send limit also applies to connect().
      const timeval limit = {10, 0};
      setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
      setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
      if (connect(s, a->ai_addr, a->ai_addrlen) == 0) {
        socket_ = s;
      } else {
        // connect() reports its time limit as EINPROGRESS.
        error = errno == EINPROGRESS ? ETIMEDOUT : errno;
        close(s);
      }
    }
    freeaddrinfo(list);
    if (socket_ < 0) {
      throw std::runtime_error("cannot connect to " + host + " port " + port +
                               ": " + strerror(error));
    }
  }
  ~Connection() { close(socket_); }
  Connection(const Connection &) = delete;
  Connection &operator=(const Connection &) = delete;

  void send(const std::string &data) {
    size_t done = 0;
    while (done < data.size()) {
      const ssize_t n = ::send(socket_, data.data() + done, data.size() - done, 0);
      if (n <= 0) throw std::runtime_error("the connection failed during a send");
      done += n;
    }
  }

  // Returns false at the end of the connection.
  bool read(char *out, size_t length) {
    while (length > 0) {
      if (position_ == filled_ && !fill()) return false;
      const size_t part = std::min(length, filled_ - position_);
      memcpy(out, buffer_ + position_, part);
      position_ += part;
      out += part;
      length -= part;
    }
    return true;
  }

  bool readLine(std::string &line) {
    line.clear();
    char c = 0;
    while (read(&c, 1)) {
      if (c == '\n') {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
      }
      line += c;
      if (line.size() > 8192) throw std::runtime_error("a line is too long");
    }
    return false;
  }

 private:
  bool fill() {
    const ssize_t n = recv(socket_, buffer_, sizeof(buffer_), 0);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      throw std::runtime_error("no data from the camera for 10 s");
    }
    if (n < 0) throw std::runtime_error(std::string("read: ") + strerror(errno));
    position_ = 0;
    filled_ = n;
    return n > 0;
  }

  int socket_ = -1;
  char buffer_[16384];
  size_t position_ = 0;
  size_t filled_ = 0;
};

struct Headers {
  int status = 0;
  size_t length = 0;
  bool hasLength = false;
};

// Reads header lines until the empty line.
bool readHeaders(Connection &c, Headers &headers) {
  std::string line;
  while (c.readLine(line)) {
    if (line.empty()) return true;
    if (line.rfind("HTTP/1.", 0) == 0 && line.size() > 9) {
      headers.status = std::atoi(line.c_str() + 9);
    }
    const std::string field = "content-length:";
    if (strncasecmp(line.c_str(), field.c_str(), field.size()) == 0) {
      headers.length = std::strtoul(line.c_str() + field.size(), nullptr, 10);
      headers.hasLength = true;
    }
  }
  return false;
}

std::string readBody(Connection &c, const Headers &headers) {
  if (headers.length > MAX_FRAME) throw std::runtime_error("the answer is too large");
  std::string body(headers.length, '\0');
  if (!c.read(body.data(), body.size())) {
    throw std::runtime_error("the answer is not complete");
  }
  return body;
}

// The control port. Throws if the camera refuses the command.
std::string control(const Options &o, const char *method, const std::string &path) {
  Connection c(o.host, o.controlPort);
  c.send(std::string(method) + " " + path + " HTTP/1.1\r\nHost: " + o.host +
         "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
  Headers headers;
  if (!readHeaders(c, headers)) throw std::runtime_error("no answer");
  const std::string body = readBody(c, headers);
  if (headers.status != 200) {
    throw std::runtime_error("the camera refused: " + std::to_string(headers.status) +
                             " " + body);
  }
  return body;
}

// Puts each JSON value on its own line, with an indent of two spaces.
std::string prettyJson(const std::string &json) {
  std::string out;
  size_t depth = 0;
  bool inText = false;
  const auto newLine = [&] { out += "\n" + std::string(depth * 2, ' '); };
  for (size_t i = 0; i < json.size(); i++) {
    const char c = json[i];
    if (inText) {
      out += c;
      if (c == '\\' && i + 1 < json.size()) {
        out += json[++i];
      } else if (c == '"') {
        inText = false;
      }
    } else if (c == '{' || c == '[') {
      out += c;
      const size_t next = json.find_first_not_of(" \t\r\n", i + 1);
      if (next != std::string::npos && (json[next] == '}' || json[next] == ']')) {
        out += json[next];
        i = next;
      } else {
        depth++;
        newLine();
      }
    } else if (c == '}' || c == ']') {
      if (depth > 0) depth--;
      newLine();
      out += c;
    } else if (c == ',') {
      out += c;
      newLine();
    } else if (c == ':') {
      out += ": ";
    } else if (!isspace(static_cast<unsigned char>(c))) {
      out += c;
      inText = c == '"';
    }
  }
  return out;
}

// `words` is a command and its arguments, for example: set quality=20
std::string runCommand(const Options &o, const std::vector<std::string> &words) {
  if (words.size() == 1 && words[0] == "status") return control(o, "GET", "/status");
  if (words.size() == 1 && words[0] == "defaults") return control(o, "POST", "/defaults");
  if (words.size() == 1 && words[0] == "restart") return control(o, "POST", "/restart");
  if (words.size() > 1 && words[0] == "set") {
    std::string path = "/set?";
    for (size_t i = 1; i < words.size(); i++) {
      if (words[i].find_first_of(" &#?\r\n") != std::string::npos) {
        throw std::runtime_error("incorrect setting: " + words[i]);
      }
      path += (i > 1 ? "&" : "") + words[i];
    }
    return control(o, "POST", path);
  }
  throw std::runtime_error("the commands are: status, set NAME=VALUE..., defaults, restart");
}

struct Totals {
  long frames = 0;
  long damaged = 0;
  double seconds = 0;
  double megabits = 0;
};

// The image port. Gives each frame to `use` until it returns false.
template <typename Use>
Totals readStream(const Options &o, Use use) {
  using Clock = std::chrono::steady_clock;
  Connection c(o.host, o.streamPort);
  c.send("GET /stream HTTP/1.1\r\nHost: " + o.host + "\r\n\r\n");
  Headers headers;
  if (!readHeaders(c, headers)) throw std::runtime_error("no answer");
  if (headers.status != 200) {
    throw std::runtime_error("the camera refused: " + std::to_string(headers.status) +
                             " " + readBody(c, headers));
  }
  Totals totals;
  const auto start = Clock::now();
  std::vector<char> frame;
  for (;;) {
    Headers part;
    if (!readHeaders(c, part)) break;
    if (!part.hasLength) continue;  // the empty line after a frame
    if (part.length < 4 || part.length > MAX_FRAME) {
      throw std::runtime_error("incorrect frame length");
    }
    frame.resize(part.length);
    if (!c.read(frame.data(), frame.size())) break;
    const auto *b = reinterpret_cast<const unsigned char *>(frame.data());
    const size_t n = frame.size();
    const bool complete =
        b[0] == 0xFF && b[1] == 0xD8 && b[n - 2] == 0xFF && b[n - 1] == 0xD9;
    totals.frames++;
    totals.damaged += !complete;
    totals.megabits += n * 8 / 1e6;
    totals.seconds = std::chrono::duration<double>(Clock::now() - start).count();
    if (complete && !use(frame, totals)) break;
    if (o.seconds > 0 && totals.seconds >= o.seconds) break;
  }
  return totals;
}

void printTotals(const Totals &t) {
  const double s = t.seconds > 0 ? t.seconds : 1;
  std::printf("%ld frames in %.1f s, %.1f frames/s, %.1f Mbit/s, %ld damaged\n",
              t.frames, t.seconds, t.frames / s, t.megabits / s, t.damaged);
}

// Measures the stream, and saves the frames if a directory is set.
int stream(const Options &o) {
  double nextReport = 1;
  const Totals totals = readStream(o, [&](const std::vector<char> &frame, const Totals &t) {
    if (!o.saveDirectory.empty()) {
      char name[32];
      std::snprintf(name, sizeof(name), "/frame-%06ld.jpg", t.frames);
      std::ofstream file(o.saveDirectory + name, std::ios::binary);
      file.write(frame.data(), frame.size());
      if (!file.flush()) throw std::runtime_error("cannot write to " + o.saveDirectory);
    }
    if (t.seconds >= nextReport) {
      printTotals(t);
      nextReport = t.seconds + 1;
    }
    return true;
  });
  std::printf("total: ");
  printTotals(totals);
  return totals.frames > 0 && totals.damaged == 0 ? 0 : 1;
}

// Holds the newest frame only. A slow window then loses frames, but the image
// is never old.
struct Newest {
  std::mutex lock;
  std::condition_variable changed;
  std::vector<char> frame;
  bool ready = false;
  bool closed = false;
};

// Shows the stream in a window and reads commands from the terminal. If the
// stream stops, for example after a loss of WiFi, it connects again.
int view(const Options &o) {
  // ffplay shows a frame at the time that the frame rate gives. With a rate
  // above the real one, each frame is late and appears at once.
  FILE *player = popen(
      "ffplay -loglevel error -autoexit -window_title ChickenCam "
      "-fflags nobuffer -flags low_delay -probesize 32 -analyzeduration 0 "
      "-f mjpeg -framerate 60 -i -", "w");
  if (player == nullptr) throw std::runtime_error("cannot start ffplay");
  std::atomic<bool> stop{false};
  std::atomic<bool> ended{false};
  Newest newest;
  std::thread window([&] {
    std::vector<char> frame;
    for (;;) {
      {
        std::unique_lock<std::mutex> hold(newest.lock);
        newest.changed.wait(hold, [&] { return newest.ready || newest.closed; });
        if (newest.closed) break;
        frame.swap(newest.frame);
        newest.ready = false;
      }
      if (fwrite(frame.data(), 1, frame.size(), player) != frame.size() ||
          fflush(player) != 0) {
        break;  // the user closed the window
      }
    }
    ended = true;
  });
  std::thread images([&] {
    std::string message;
    while (!stop && !ended) {
      std::string reason = "the camera closed the stream";
      try {
        readStream(o, [&](const std::vector<char> &frame, const Totals &) {
          if (!message.empty()) std::cout << "connected again" << std::endl;
          message.clear();
          {
            const std::lock_guard<std::mutex> hold(newest.lock);
            newest.frame = frame;
            newest.ready = true;
          }
          newest.changed.notify_one();
          return !stop && !ended;
        });
      } catch (const std::exception &e) {
        reason = e.what();
      }
      if (stop || ended) break;
      if (reason != message) std::cout << reason << ", trying again" << std::endl;
      message = reason;
      std::this_thread::sleep_for(std::chrono::seconds(1));
    }
  });
  std::cout << "commands: status, set NAME=VALUE..., defaults, restart, quit" << std::endl;
  std::string line;
  while (!ended) {
    pollfd input = {STDIN_FILENO, POLLIN, 0};
    if (poll(&input, 1, 200) <= 0) continue;
    if (!std::getline(std::cin, line) || line == "quit") break;
    std::vector<std::string> words;
    for (size_t i = 0; i < line.size();) {
      const size_t end = std::min(line.find(' ', i), line.size());
      if (end > i) words.push_back(line.substr(i, end - i));
      i = end + 1;
    }
    if (words.empty()) continue;
    try {
      std::cout << prettyJson(runCommand(o, words)) << std::endl;
    } catch (const std::exception &e) {
      std::cout << "error: " << e.what() << std::endl;
    }
  }
  stop = true;
  images.join();
  {
    const std::lock_guard<std::mutex> hold(newest.lock);
    newest.closed = true;
  }
  newest.changed.notify_one();
  window.join();
  pclose(player);
  return 0;
}

int usage() {
  std::cerr << "Usage: camclient [options] HOST COMMAND\n\n"
               "  status              show the state of the camera\n"
               "  set NAME=VALUE...   change settings: size, quality, brightness,\n"
               "                      mirror, flip, night, lamp\n"
               "  defaults            set all settings to their start values\n"
               "  restart             restart the camera\n"
               "  stream              read the images and measure the data rate\n"
               "  view                show the images and read commands (needs ffplay)\n\n"
               "Options:\n"
               "  --seconds N         stop the stream after N seconds\n"
               "  --save DIR          write each frame of `stream` to DIR\n"
               "  --control-port N    default 80\n"
               "  --stream-port N     default 81\n";
  return 2;
}

}  // namespace

int main(int argc, char **argv) {
  signal(SIGPIPE, SIG_IGN);
  Options o;
  std::vector<std::string> words;
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    if (a.rfind("--", 0) != 0) {
      words.push_back(a);
      continue;
    }
    if (i + 1 >= argc) return usage();
    const std::string value = argv[++i];
    if (a == "--seconds") {
      o.seconds = std::atoi(value.c_str());
      if (o.seconds <= 0) return usage();
    } else if (a == "--save") {
      o.saveDirectory = value;
    } else if (a == "--control-port") {
      o.controlPort = value;
    } else if (a == "--stream-port") {
      o.streamPort = value;
    } else {
      return usage();
    }
  }
  if (words.size() < 2) return usage();
  o.host = words[0];
  words.erase(words.begin());
  try {
    if (words.size() == 1 && words[0] == "stream") return stream(o);
    if (words.size() == 1 && words[0] == "view") return view(o);
    std::cout << prettyJson(runCommand(o, words)) << std::endl;
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "error: " << e.what() << std::endl;
    return 1;
  }
}
