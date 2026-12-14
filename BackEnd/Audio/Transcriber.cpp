#include "AudioImporter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>

namespace Audio
{
    namespace
    {
        constexpr int Fps = 50, Hop = SampleRate / Fps, Window = 7 * Hop, Size = 4096;
        constexpr float Tau = 2 * std::numbers::pi_v<float>;
        using Complex = std::complex<float>;
        constexpr int Low = 30, High = 90;
        struct Frame
        {
            std::array<float, High-Low+1> Levels{};
            float Peak = 0;
            float Flux = 0;
            int Drum = 0;
        };

        // 140 ms Hann 窗，20 ms 步长。旋转因子和位反转表在一首曲子里只构建一次。
        class Spectrum
        {
            std::array<Complex, Size> bins{};
            std::array<Complex, Size/2> roots{};
            std::array<float, Window> window{};
            std::array<int, Size> reversed{};
            std::array<float, Size/2> last{};
        public:
            Spectrum()
            {
                for (int i = 0; i < Window; ++i) window[i] = .5f - .5f * std::cos(Tau*i/Window);
                for (int i = 0; i < Size/2; ++i) roots[i] = std::polar(1.f, -Tau*i/Size);
                for (int i = 1; i < Size; ++i) reversed[i] = (reversed[i/2] >> 1) | ((i&1) * (Size/2));
            }

            Frame Analyze(std::span<const float> samples, int center)
            {
                bins.fill({});
                for (int i=0; i<Window; ++i)
                {
                    const int pos = center + i - Window/2;
                    if (pos >= 0 && size_t(pos) < samples.size()) bins[reversed[i]] = samples[pos] * window[i];
                }
                for (int half=1; half<Size; half*=2)
                    for (int base=0; base<Size; base+=2*half)
                        for (int k=0; k<half; ++k)
                        {
                            auto& a = bins[base+k];
                            auto& b = bins[base+k+half];
                            const auto t = b * roots[k*(Size/2/half)];
                            b = a-t;
                            a += t;
                        }

                Frame frame;
                float low = 0, body = 0, high = 0;
                auto& maximum = frame.Peak;
                std::array<float, Size/2> mag{};
                for (int k=12; k<Size/2; ++k)
                {
                    const float m = mag[k] = std::abs(bins[k]) * (4.f/Window);
                    const float rise = std::max(0.f, m-last[k]);
                    last[k] = m;
                    if (k < 44) low += rise;
                    else if (k < 700) body += rise;
                    else high += rise;
                    if (k < 520) maximum = std::max(maximum, m);
                }
                frame.Flux = low + body + high;
                // 只把低频冲击或宽带瞬态送入可选的节奏声部。
                if (low > .42f * frame.Flux) frame.Drum = 36;
                else if (high > .25f * frame.Flux) frame.Drum = high > body * 2 ? 42 : 38;

                if (maximum < .0001f) return frame;
                std::array<float, 128> pitches{};
                for (int k=14; k<520; ++k)
                {
                    if (mag[k] < maximum * .055f || mag[k] <= mag[k-1] || mag[k] < mag[k+1]) continue;
                    const float d = .5f*(mag[k-1]-mag[k+1]) / (mag[k-1]-2*mag[k]+mag[k+1]);
                    const float freq = (k+d)*SampleRate/Size;
                    const float pitch = 69+12*std::log2(freq/440);
                    const int p = int(std::round(pitch));
                    if (p < 30 || p > 90 || std::abs(pitch-p) > .46f) continue;
                    pitches[p] = std::max(pitches[p], mag[k]);
                }

                // 逐音高跟踪，不因另一个音盖住当前音而重复触发。先用原始频谱抑制泛音。
                for (int p=Low; p<=High; ++p)
                {
                    float level = pitches[p];
                    if (!level) continue;
                    for (int interval : {12, 19, 24, 28, 31})
                        if (p >= Low+interval && pitches[p-interval] > level*1.12f) level *= .15f;
                    frame.Levels[p-Low] = level;
                }
                return frame;
            }
        };

        // 节奏强度的归一化自相关。估计失败时仍保留真实起音时间。
        double Tempo(const std::vector<Frame>& frames, std::stop_token stop)
        {
            if (frames.size() < 150) return 120;
            std::vector<double> novelty;
            double mean = 0;
            for (const auto& frame : frames)
            {
                mean += .08*(frame.Flux-mean);
                novelty.push_back(std::sqrt(std::max(0., frame.Flux-mean)));
            }
            std::array<double, 62> scores{};
            for (int lag=16; lag<=61 && !stop.stop_requested(); ++lag)
            {
                double a=0, b=0, cross=0;
                for (size_t i=lag; i<novelty.size(); ++i)
                {
                    const double x=novelty[i], y=novelty[i-lag];
                    cross += x*y;
                    a += x*x;
                    b += y*y;
                }
                scores[lag] = cross/std::sqrt(a*b+1e-16);
            }
            int lag = int(std::max_element(scores.begin()+17,scores.begin()+61)-scores.begin());
            if (scores[lag] < .20) return 120;
            // 密集的八分音符容易被当成四分音符。近似并列时结合隔拍重音判断。
            if (lag <= 23)
            {
                const int half = int(std::max_element(scores.begin()+2*lag-1,scores.begin()+2*lag+2)-scores.begin());
                if (scores[half] > scores[lag]*.90) lag = half;
            }
            const double curve = scores[lag-1]-2*scores[lag]+scores[lag+1];
            const double delta = curve < -1e-8 ? .5*(scores[lag-1]-scores[lag+1])/curve : 0;
            return std::round(600.*Fps/(lag+std::clamp(delta,-.5,.5)))/10;
        }

        struct Event { int Start, End, Pitch, Part; float Peak; };

        void Trace(const std::vector<Frame>& frames, int pitch, float gate, std::vector<Event>& events)
        {
            const auto level = [pitch](const Frame& f) { return f.Levels[pitch-Low]; };
            const int count = int(frames.size());
            // 每个音高只从明显上升沿起音。短缺口、余音回升和弱泛音不重新起音。
            for (int i=0; i<count; ++i)
            {
                const float now = level(frames[i]);
                if (now < gate || now < frames[i].Peak*.17f || (i && now<=level(frames[i-1]) && now<gate*3)) continue;
                int start=i;
                while (start>0 && start>i-3 && level(frames[start-1]) > now*.27f) --start;
                float peak=now;
                int last=i;
                for (int j=i+1; j<count && j<=last+3; ++j)
                {
                    const float m = level(frames[j]);
                    if (j-i>=6 && m>gate && m>frames[j].Peak*.22f && m>1.75f*level(frames[j-2]) &&
                        level(frames[j-2])<peak*.44f && m>peak*.5f) break;
                    if (m>std::max(peak*.15f, gate*.6f)) last=j;
                    peak=std::max(peak,m);
                }
                if (last-i>=3)
                {
                    float attack = 0, mix = 0, prior = 0;
                    if (i>=3)
                    {
                        prior=level(frames[i-2]);
                        for (int j=std::max(0,i-5); j<i-2; ++j) prior=std::min(prior,level(frames[j]));
                    }
                    for (int j=i; j<=std::min(i+5,last); ++j)
                    {
                        attack=std::max(attack,level(frames[j]));
                        mix=std::max(mix,frames[j].Peak);
                    }
                    if (attack>=gate*1.45f && attack>=mix*.27f && attack>prior*1.65f && attack>=peak*.36f)
                    {
                        // Hann 窗会在触弦前出现弱能量，从半峰附近定位实际起音。
                        while (start<last && level(frames[start])<attack*.40f) ++start;
                        if (last-start>=2) events.push_back({start,last+1,pitch,0,attack});
                    }
                }
                i=last;
            }
        }

        void AssignVoices(std::vector<Event>& events)
        {
            std::ranges::stable_sort(events, {}, &Event::Start);
            std::vector<Event> kept;
            for (size_t i=0; i<events.size();)
            {
                size_t j=i;
                const Event *bass=nullptr, *lead=nullptr, *inner=nullptr;
                const auto score=[](const Event& n) {
                    return n.Peak * (1+.04f*(n.Pitch-55)) * std::min(1.f,(n.End-n.Start)/8.f);
                };
                for (; j<events.size() && events[j].Start-events[i].Start<=4; ++j)
                {
                    const auto& n = events[j];
                    if (n.Pitch<=54)
                    {
                        if (!bass || n.Peak>bass->Peak) bass=&n;
                    }
                    else if (!lead || score(n)>score(*lead)) lead=&n;
                }
                if (lead)
                {
                    // 相邻分组可能各自偏向边界。极短间隔只保留更清晰的一次起音。
                    auto prior=std::find_if(kept.rbegin(),kept.rend(),[&](const auto& e) {
                        return e.Part==0 || e.Start+5<=lead->Start;
                    });
                    if (prior!=kept.rend() && prior->Part==0 && prior->Start+5>lead->Start)
                    {
                        if (score(*prior) >= score(*lead)) lead=nullptr;
                        else kept.erase(std::next(prior).base());
                    }
                }
                if (lead)
                {
                    // 同次触弦的内声部和低音按主音起音对齐，避免量化后变成密集的错拍。
                    kept.push_back(*lead);
                    for (size_t k=i; k<j; ++k)
                    {
                        const auto& n = events[k];
                        if (n.Pitch<=54 || n.Pitch>lead->Pitch-3 || n.Peak<lead->Peak*.34f) continue;
                        if (!inner || n.Peak>inner->Peak) inner=&n;
                    }
                    if (inner && inner->End >= lead->Start+3)
                    {
                        kept.push_back(*inner);
                        kept.back().Part=1;
                        kept.back().Start=lead->Start;
                    }
                }
                if (bass && (!lead || bass->End >= lead->Start+3))
                {
                    kept.push_back(*bass);
                    kept.back().Part=2;
                    if (lead) kept.back().Start=lead->Start;
                }
                i=j;
            }
            events.swap(kept);
        }
    }

    std::string Transcribe(std::span<const float> mono, Interpreter::MidiSong& output, std::stop_token stop)
    {
        if (mono.size() < Hop*4 || mono.size() > MaxSeconds*SampleRate)
            return "请使用 0.08 秒至 30 分钟的音频";
        std::vector<Frame> frames;
        frames.reserve((mono.size()+Hop-1)/Hop);
        Spectrum spectrum;
        float maxTone = 0, maxFlux = 0;
        for (int i=0; i<int(mono.size()); i+=Hop)
        {
            if (stop.stop_requested()) return "已取消音频分析";
            auto& f = frames.emplace_back(spectrum.Analyze(mono,i));
            maxFlux = std::max(maxFlux,f.Flux);
            maxTone = std::max(maxTone,f.Peak);
        }
        std::vector<Event> events;
        for (int p=Low; p<=High; ++p)
        {
            if (stop.stop_requested()) return "已取消音频分析";
            Trace(frames,p,std::max(.00015f,maxTone*.028f),events);
        }
        AssignVoices(events);

        float mean = 0;
        int last = -10;
        for (int i=1; i+1<int(frames.size()); ++i)
        {
            const auto& f = frames[i];
            if (f.Drum && f.Flux > std::max({.003f,mean*2.5f,maxFlux*.08f}) &&
                f.Flux > frames[i-1].Flux && f.Flux >= frames[i+1].Flux && i-last >= 5)
            {
                events.push_back({i,i+3,f.Drum,3,f.Flux});
                last = i;
            }
            mean += (f.Flux-mean)*.06f;
        }
        if (events.empty()) return "没有识别到稳定音高或节奏，请检查音量或更换伴奏";
        const double bpm = Tempo(frames, stop);
        if (stop.stop_requested()) return "已取消音频分析";
        Interpreter::MidiSong song;
        song.Format = Interpreter::MidiFormat::SynchronousTracks;
        song.TimeDivision.TicksPerQuarterNote = 960;
        const auto us = uint32_t(std::llround(60000000./bpm));
        if (song.TempoMap.Build(song.TimeDivision, {{0,us}})) return "无法建立音频时间轴";
        song.DurationMicroseconds = mono.size()*1000000ULL/SampleRate;
        const auto tick = [us](uint64_t time) { return (time*960+us/2)/us; };
        song.EndTick = tick(song.DurationMicroseconds);
        std::array names{"突出旋律","和声","低音","节奏估计"};
        std::array<size_t,4> tracks{};
        for (int part=0; part<4; ++part)
            if (std::ranges::any_of(events,[&](const Event& e) { return e.Part==part; }))
            {
                tracks[part] = song.TrackNames.size();
                song.TrackNames.emplace_back(names[part]);
            }
        std::ranges::stable_sort(events, {}, &Event::Start);
        for (auto e : events)
        {
            const auto begin = tick(e.Start*(1000000ULL/Fps));
            const auto end = std::min(song.EndTick,tick(e.End*(1000000ULL/Fps)));
            if (end <= begin) continue;
            const auto level = e.Peak / std::max(.000001f, e.Part == 3 ? maxFlux : maxTone);
            song.Notes.push_back({tracks[e.Part], uint8_t(e.Part == 3 ? 9 : e.Part), uint8_t(e.Pitch),
                uint8_t(25+std::round(102*std::sqrt(level))),0,begin,end,end});
        }
        if (song.Notes.empty()) return "没有识别到可用的音符";
        output = std::move(song);
        return {};
    }
}
