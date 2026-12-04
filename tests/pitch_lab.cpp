#include "pitch_lab.hpp"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numbers>
#include <thread>
#include <vector>
using namespace antivals;
void require(bool condition, const char* what) {
    if (!condition) { std::cerr << "FAIL: " << what << '\n'; std::exit(1); }
}
double cents(double actual, double reference) { return 1200*std::log2(actual/reference); }
int main() {
    PitchLab lab;
    require(!lab.prepare(0) && lab.requiredSamples()==0, "invalid rate");
    require(!lab.prepare(12000, 0, 1000), "invalid range");
    double maxY=0, maxN=0, gainDelta=0;
    int cases=0;
    for (double rate : {11025.,12000.,24000.}) {
        require(lab.prepare(rate), "prepare");
        std::vector<float> signal(lab.requiredSamples());
        require(!lab.analyze(std::span<const float>{}).yin.voiced, "invalid size");
        auto silent=lab.analyze(signal);
        require(!silent.yin.voiced && !silent.nsdf.voiced, "silence");
        std::fill(signal.begin(),signal.end(),0.7f);
        auto dc=lab.analyze(signal);
        require(!dc.yin.voiced && !dc.nsdf.voiced, "DC");
        signal[0]=std::numeric_limits<float>::infinity();
        auto invalid=lab.analyze(signal);
        require(!invalid.yin.voiced && !invalid.nsdf.voiced, "nonfinite");
        for (double hz : {80.,110.,220.,440.,660.,900.}) {
            for (int timbre : {0,1}) {
                Candidates ref{};
                for (double db : {0.,-48.,-24.,-6.,6.,12.}) {
                    const double gain=std::pow(10.,db/20.);
                    for (std::size_t i=0;i<signal.size();++i) {
                        const double p=2*std::numbers::pi*hz*i/rate+0.31;
                        signal[i]=static_cast<float>(gain*(timbre ? 0.65*std::sin(p)+0.22*std::sin(2*p)+0.12*std::sin(3*p) : std::sin(p)));
                    }
                    auto e=lab.analyze(signal);
                    require(e.yin.voiced && e.nsdf.voiced, "clean voiced");
                    maxY=std::max(maxY,std::abs(cents(e.yin.hz,hz)));
                    maxN=std::max(maxN,std::abs(cents(e.nsdf.hz,hz)));
                    if (db==0) ref=e;
                    gainDelta=std::max({gainDelta,std::abs(cents(e.yin.hz,ref.yin.hz)),std::abs(cents(e.nsdf.hz,ref.nsdf.hz))});
                    ++cases;
                }
            }
        }
    }
    std::cout << "cases=" << cases << " max_yin_cents=" << maxY << " max_nsdf_cents=" << maxN << " max_gain_delta_cents=" << gainDelta << '\n';
    require(maxY<5 && maxN<5, "clean synthetic error");
    require(gainDelta<0.01, "gain invariance");
    Spsc<std::uint32_t,8> queue;
    std::uint32_t v=0;
    require(!queue.pop(v), "empty");
    for (std::uint32_t i=0;i<8;++i) require(queue.push(i),"fill");
    require(!queue.push(99),"full reject");
    for (std::uint32_t i=0;i<8;++i) require(queue.pop(v)&&v==i,"FIFO");
    constexpr std::uint32_t count=200000;
    std::jthread producer([&]{for(std::uint32_t i=0;i<count;++i) while(!queue.push(i)) std::this_thread::yield();});
    for(std::uint32_t i=0;i<count;++i) {
        while(!queue.pop(v)) std::this_thread::yield();
        require(v==i,"concurrent FIFO");
    }
    producer.join();
    require(!queue.pop(v),"drained");
    std::cout << "spsc_events=" << count << '\n';
}
