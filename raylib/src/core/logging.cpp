#include "logging.hpp"

namespace su57 {

namespace {
// Se escribe en bloques de 512 registros (~160 kB). Una llamada a fwrite por
// muestra a 240 Hz saturaria el sistema de archivos con escrituras diminutas;
// agrupando, el coste por muestra es despreciable.
constexpr std::size_t FLUSH_EVERY = 512;
}  // namespace

FlightLogger::~FlightLogger() { close(); }

bool FlightLogger::open(const std::string& path, int decimation) {
    close();
    file_ = std::fopen(path.c_str(), "wb");
    if (!file_) return false;
    decimation_ = decimation > 0 ? decimation : 1;
    step_ = 0;
    written_ = 0;
    buffer_.clear();
    buffer_.reserve(FLUSH_EVERY);
    return true;
}

void FlightLogger::flush() {
    if (!file_ || buffer_.empty()) return;
    std::fwrite(buffer_.data(), sizeof(FlightRecord), buffer_.size(), file_);
    buffer_.clear();
}

void FlightLogger::close() {
    if (!file_) return;
    flush();
    std::fclose(file_);
    file_ = nullptr;
}

void FlightLogger::write(const FlightRecord& rec) {
    if (!file_) return;
    if (step_++ % decimation_ != 0) return;
    buffer_.push_back(rec);
    ++written_;
    if (buffer_.size() >= FLUSH_EVERY) flush();
}

}  // namespace su57
