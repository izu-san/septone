#include "diagnostics.hpp"
#include "video.hpp"
#include "resolver.hpp"
#include <fstream>
#include <string_view>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

namespace play {
namespace {
void require(bool ok) {
    if (!ok) {
        throw std::runtime_error("unsupported or corrupt visual");
    }
}

// Large APP segments can push the JPEG scan beyond FFmpeg's probe window.
// Open one still without allowing image2 to interpret a filename pattern.
const AVInputFormat *jpegFormat(const std::filesystem::path &path) {
    auto ext = assets::fold(path.extension().string());
    if (ext != ".jpg" && ext != ".jpeg") {
        return nullptr;
    }

    char header[3];
    std::ifstream file(path, std::ios::binary);
    if (!file.read(header, sizeof header) ||
        std::string_view(header, sizeof header) != "\xff\xd8\xff") {
        return nullptr;
    }

    auto format = av_find_input_format("jpeg_pipe");
    require(format);
    return format;
}

struct Decoder {
    AVFormatContext *file = nullptr;
    AVCodecContext *codec = nullptr;
    AVPacket *packet = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    AVDictionary *options = nullptr;

    ~Decoder() {
        if (file) {
            file->interrupt_callback = {};
        }
        av_dict_free(&options);
        av_frame_free(&frame);
        av_packet_free(&packet);
        avcodec_free_context(&codec);
        avformat_close_input(&file);
    }

    void run(const std::filesystem::path &path, bool layer, std::stop_token stop,
             const std::atomic<int64_t> &target, std::atomic<Image> &out,
             skin::Sheet *still = nullptr) {
        file = avformat_alloc_context();
        require(file && packet && frame);
        file->interrupt_callback = {
            [](void *data) -> int {
                return static_cast<std::stop_token *>(data)->stop_requested();
            },
            &stop};
        require(av_dict_set(&options, "protocol_whitelist", "file", 0) >= 0);
        require(av_dict_set(&options, "format_whitelist",
                            still ? "bmp_pipe,jpeg_pipe"
                                  : "bmp_pipe,png_pipe,jpeg_pipe,avi,asf,mov,mp4,m4a,3gp,"
                                    "3g2,mj2,mpeg,mpegvideo,matroska,webm,ogg,flv,mpegts",
                            0) >= 0);
        auto jpeg = jpegFormat(path);
        require(avformat_open_input(&file, path.c_str(), jpeg, &options) >= 0);
        // MPEG program streams may not advertise any tracks until probing.
        if (file->nb_streams == 0) {
            file->max_analyze_duration = 1000000;
            require(avformat_find_stream_info(file, nullptr) >= 0);
        }
        const AVCodec *decoder = nullptr;
        int index = av_find_best_stream(file, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
        require(index >= 0 && decoder);
        auto stream = file->streams[index];
        codec = avcodec_alloc_context3(decoder);
        require(codec && avcodec_parameters_to_context(codec, stream->codecpar) >= 0);
        codec->max_pixels = 4096 * 4096;
        codec->thread_count = 1;
        require(avcodec_open2(codec, decoder, nullptr) >= 0);
        std::optional<int64_t> first;
        int64_t time = 0;
        Image pending;
        std::unique_ptr<SwsContext, decltype(&sws_freeContext)> scale(nullptr, sws_freeContext);
        while (!stop.stop_requested()) {
            int rc = avcodec_receive_frame(codec, frame);
            if (rc == AVERROR_EOF) {
                if (pending) {
                    out.store(std::move(pending));
                }
                require(first.has_value());
                return;
            }

            if (rc == AVERROR(EAGAIN)) {
                av_packet_unref(packet);
                int read = av_read_frame(file, packet);
                if (read == AVERROR_EOF) {
                    require(avcodec_send_packet(codec, nullptr) >= 0);
                } else {
                    require(read >= 0);
                    if (packet->stream_index == index) {
                        require(avcodec_send_packet(codec, packet) >= 0);
                    }
                }
                continue;
            }

            require(rc >= 0 && frame->width > 0 && frame->height > 0 &&
                    int64_t(frame->width) * frame->height <= 4096 * 4096);
            auto pts = frame->best_effort_timestamp;
            if (pts == AV_NOPTS_VALUE) {
                pts = frame->pts;
            }

            if (pts == AV_NOPTS_VALUE) {
                time = first ? time + 33333 : 0;
            } else {
                auto us = av_rescale_q(pts, stream->time_base, AVRational{1, 1000000});
                require(us >= -1000000000000LL && us <= 1000000000000LL);
                time = std::max(time, us - first.value_or(us));
                if (!first) {
                    first = us;
                }
            }

            if (!first) {
                first = 0;
            }
            // During catch-up, publish only the last due frame before the
            // next future timestamp (or EOF).
            if (pending && time > target.load()) {
                out.store(std::move(pending));
            }

            while (time > target.load() && !stop.stop_requested()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }

            if (stop.stop_requested()) {
                return;
            }

            auto im = std::make_shared<Pixels>();
            im->timeUs = time;
            im->width = still ? frame->width : std::min(frame->width, 960);
            im->height = still ? frame->height : std::min(frame->height, 720);
            im->data.resize(im->width * im->height + 16);
            scale.reset(sws_getCachedContext(
                scale.release(), frame->width, frame->height, AVPixelFormat(frame->format),
                im->width, im->height, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr));
            uint8_t *dst[] = {reinterpret_cast<uint8_t *>(im->data.data()), nullptr, nullptr,
                              nullptr};
            int stride[] = {4 * im->width, 0, 0, 0};
            require(scale && sws_scale(scale.get(), frame->data, frame->linesize, 0, frame->height,
                                       dst, stride) == im->height);
            if (still) {
                im->data.resize(im->width * im->height);
                still->width = im->width;
                still->height = im->height;
                still->pixels = std::move(im->data);
                return;
            }

            for (auto &v : im->data) {
                auto a = v >> 24;
                if (layer && !(v & 0xffffff)) {
                    v = 0;
                } else if (a != 255) {
                    v = (a << 24) | ((((v >> 16) & 255) * a / 255) << 16) |
                        ((((v >> 8) & 255) * a / 255) << 8) | ((v & 255) * a / 255);
                }
            }

            if (jpeg) {
                out.store(std::move(im));
                return;
            }

            if (time + 40000 < target.load()) {
                pending = std::move(im);
            } else {
                pending.reset();
                out.store(std::move(im));
            }
        }
    }
};
} // namespace

std::shared_ptr<const skin::Sheet> artwork(const std::filesystem::path &path) {
    require(std::filesystem::file_size(path) <= 64u * 1024 * 1024);
    auto sheet = std::make_shared<skin::Sheet>(0u);
    std::atomic<Image> unused;
    Decoder{}.run(path, false, {}, std::atomic<int64_t>{0}, unused, sheet.get());
    return sheet;
}

struct Video::Job {
    uint32_t id;
    std::string name;
    std::filesystem::path dir;
    bool layer;
    std::stop_source cancel;
    std::atomic<int64_t> target{};
    std::atomic<Image> latest;
};

Video::~Video() {
    if (active) {
        active->cancel.request_stop();
    }
}

void Video::decode(std::stop_token stop) {
    while (!stop.stop_requested()) {
        std::shared_ptr<Job> job;
        {
            std::unique_lock lock(mutex);
            if (!changed.wait(lock, stop, [&] { return bool(pending); })) {
                return;
            }

            job = std::move(pending);
        }

        try {
            assets::Resolver resolver{std::filesystem::canonical(job->dir), {}};
            auto file = resolver.resolve(
                job->name, {"", ".png", ".bmp", ".jpg", ".mpg", ".mp4", ".avi", ".wmv"});
            require(!file.empty());
            Decoder{}.run(file, job->layer, job->cancel.get_token(), job->target, job->latest);
        } catch (const std::exception &ex) {
            job->latest.store(nullptr);
            if (!job->cancel.stop_requested()) {
                diagnostics::record("warn assets bga_load_failed_omitted");
                std::fprintf(stderr, "BGA %u omitted: %s\n", job->id, ex.what());
            }
        }
    }
}

Image Video::sample(std::optional<Cue> cue, int64_t now, const Timeline &timeline,
                    const std::filesystem::path &dir, bool layer) {
    if (current != cue) {
        if (active) {
            active->cancel.request_stop();
        }
        active.reset();
        current = cue;
        if (cue) {
            active = std::make_shared<Job>();
            active->id = cue->id;
            if (auto it = timeline.images.find(cue->id); it != timeline.images.end()) {
                active->name = it->second;
            }
            active->dir = dir;
            active->layer = layer;
            active->target = now - cue->timeUs;
            if (!worker.joinable()) {
                worker = std::jthread([this](std::stop_token stop) { decode(stop); });
            }
            {
                std::lock_guard lock(mutex);
                pending = active;
            }
            changed.notify_one();
        }
    }

    if (!active) {
        return {};
    }

    active->target = now - cue->timeUs;
    return active->latest.load();
}
} // namespace play
