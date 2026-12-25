#include "MovieClock.h"
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace std::chrono_literals;
using helen::knight::MovieClock;

/** @brief Fail the executable on incorrect acquisition, display boundaries or cancellation. */
void Check(bool valid, const char* description) {
    if (!valid) { throw std::runtime_error(description); }
}

/** @brief Use deterministic synthetic frames with no game content. */
MovieClock::Grid Sample(unsigned int id) {
    std::mt19937 generator(id);
    MovieClock::Grid picture;
    for (double& pixel : picture) { pixel = generator() % 256; }
    return picture;
}

/** @brief Produce four short tracks with an intentional identical frame across movies. */
helen::CaptionCatalog::Tracks WriteIndex(const std::filesystem::path& path) {
    Check(!std::filesystem::exists(path), "Use a fresh test path");
    std::ofstream index(path, std::ios::binary);
    index.exceptions(std::ios::badbit | std::ios::failbit);
    index.write("HKM2", 4);
    helen::CaptionCatalog::Tracks tracks;
    for (unsigned int i = 0; i < 4; ++i) {
        const std::string name = "movie:" + std::to_string(i);
        const std::uint32_t size = static_cast<std::uint32_t>(name.size());
        const std::uint32_t count = 24;
        index.write(reinterpret_cast<const char*>(&size), 4);
        index.write(reinterpret_cast<const char*>(&count), 4);
        index.write(name.data(), size);
        for (unsigned int j = 0; j < count; ++j) {
            for (double pixel : Sample(j == 21 ? 21 : i * 100 + j)) {
                index.put(static_cast<char>(static_cast<unsigned char>(pixel)));
            }
        }
        tracks[std::wstring(name.begin(), name.end())].push_back({100ms, 300ms, L"Test", std::nullopt});
    }
    return tracks;
}

/** @brief Test the production matcher, including silence before and after a caption and loss of focus. */
int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    try {
        const auto tracks = WriteIndex(argv[1]);
        MovieClock clock(argv[1], tracks);
        Check(!clock.Observe(Sample(1)), "One frame must not acquire");
        Check(!clock.Observe(Sample(2)), "Before start");
        Check(clock.Observe(Sample(3)), "Inclusive start");
        Check(clock.Observe(Sample(3)), "Paused on matching frame");
        Check(clock.Observe(Sample(8)), "Last eligible frame");
        Check(!clock.Observe(Sample(9)), "Exclusive end");
        Check(!clock.Observe(Sample(103)), "Different movie");
        Check(clock.Observe(Sample(104)), "Acquired second movie");
        Check(!clock.Observe({}), "Black screen");
        Check(!clock.Observe(Sample(105)), "Reacquire after blank");
        Check(clock.Observe(Sample(106)), "Reacquired");
        clock.Reset();
        Check(!clock.Observe(Sample(107)), "Focus loss");
        Check(!clock.Observe(Sample(21)), "Ambiguous movie");
        Check(!clock.Observe(Sample(2000)), "Unknown frames");
        std::ofstream(argv[1], std::ios::app | std::ios::binary).put('X');
        try {
            MovieClock corrupted(argv[1], tracks);
        } catch (const std::runtime_error&) {
            std::cout << "PASS movie clock and invalid index rejection\n";
            return 0;
        }
        throw std::runtime_error("Trailing bytes were accepted");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
