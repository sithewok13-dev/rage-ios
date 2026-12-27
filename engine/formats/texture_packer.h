// Packs textures for the GPU beside whatever else a level's loading does.
//
//   TexturePacker packer;
//   packer.add(index, std::move(unpacked), [](Texture t) { return compressTexture(t, true, formats); });  // any number
//   packer.finish(scene.textures);  // waits, and puts each in its place; the name stays that of the place. More may follow
//
// Unpacked they are large, so add() waits while too much of that is about. Destroyed before finish(), it drops what has
// not been begun and waits only for what has. What goes wrong in a thread is thrown by finish().
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "engine/scene/scene.h"

namespace rage {

class TexturePacker {
public:
    using Pack = std::function<Texture(Texture)>;
    static constexpr size_t kMostBytes = 6 << 20;  // unpacked, waiting or being packed. A larger one goes alone

    explicit TexturePacker(size_t mostBytes = kMostBytes);
    ~TexturePacker();
    TexturePacker(const TexturePacker&) = delete;
    TexturePacker& operator=(const TexturePacker&) = delete;

    void add(uint32_t place, Texture unpacked, Pack pack);
    void finish(std::vector<Texture>& textures);

    size_t packed() const { return packed_; }          // after finish()
    double secondsWaited() const { return waited_; }   // by whoever calls add() and finish()

private:
    struct Job {
        uint32_t place = 0;
        size_t bytes = 0;
        Texture texture;
        Pack pack;
    };
    void work();
    void stop();

    const size_t most_;
    std::mutex mutex_;
    std::condition_variable more_, room_;
    std::deque<Job> waiting_;
    std::vector<std::pair<uint32_t, Texture>> done_;
    std::vector<std::thread> threads_;
    std::exception_ptr failure_;
    size_t bytes_ = 0, packed_ = 0;
    double waited_ = 0;
    bool over_ = false;
};

}  // namespace rage
