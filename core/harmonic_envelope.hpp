#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
namespace antivals {
// Fixed-size cycle-domain spectral envelope reconstruction. Only admitted
// for dense, strongly periodic, band-limited cycles; no noise synthesis.
// No lookahead, dynamic memory, external FFT or host ABI changes.
class HarmonicEnvelope {
public:
    static constexpr unsigned size=128;
    using Table=std::array<float,size>;
    void prepare() noexcept {
        for(unsigned i=0;i<size/2;++i)twiddle_[i]=std::polar(1.,-2*std::numbers::pi*i/size);
    }
    template<class Read> bool build(double source,double period,double ratio,Read&& read,Table& table)const noexcept {
        if(period<120||std::abs(ratio-1)<.025)return false;
        std::array<std::complex<double>,size> x{};
        std::array<double,size> original{};
        double aa=0,bb=0,ab=0,sourcePeak=0;
        for(unsigned i=0;i<size;++i){
            const double p=source-period+period*i/size;double a=0,b=0;
            if(!read(p,a)||!read(p-period,b))return false;
            x[i]=a;original[i]=a;sourcePeak=std::max(sourcePeak,std::abs(a));aa+=a*a;bb+=b*b;ab+=a*b;
        }
        if(aa<1e-14||bb<1e-14||ab<.975*std::sqrt(aa*bb)||aa/bb<.67||aa/bb>1.5)return false;
        fft(x,false);
        std::array<double,size/2+1> magnitude{},logmag{};
        double peak=0,total=0,top=0;
        for(unsigned k=1;k<size/2;++k){magnitude[k]=std::abs(x[k]);peak=std::max(peak,magnitude[k]);total+=std::norm(x[k]);if(k>=size/3)top+=std::norm(x[k]);}
        if(peak<1e-10||total<=0||top>.015*total)return false;
        unsigned dense=0;
        for(unsigned k=1;k<size/2;++k){
            dense+=magnitude[k]>.035*peak;
            logmag[k]=std::log(std::max(magnitude[k],peak*1e-5));
        }
        if(dense<5)return false;
        // Interleaved original PCM checks the cycle model against samples
        // not used by its FFT. Reject aliased or non-bandlimited cycles,
        // instead of silently removing breath/sibilant residual energy.
        double residual=0,midEnergy=0;
        for(unsigned i=0;i<size;++i){
            double actual=0;
            if(!read(source-period+period*(i+.5)/size,actual))return false;
            const double predicted=.5*(original[i]+original[(i+1)&(size-1)]);
            residual+=(actual-predicted)*(actual-predicted);midEnergy+=actual*actual;
        }
        if(midEnergy<1e-14||residual>.025*midEnergy)return false;

        // Re-sample the measured smooth log-amplitude envelope on the
        // shifted harmonic grid. Keep the source harmonic phase. A bounded
        // gain avoids boosting nulls; never manufacture a missing harmonic.
        const double densityGain=std::min(ratio,std::sqrt(ratio));
        for(unsigned k=1;k<size/2;++k){
            const double q=k*ratio;
            double gain=1;
            if(q>=1&&q<=size/2-2&&magnitude[k]>peak*1e-4){
                const auto j=static_cast<unsigned>(std::clamp(std::round(q),2.,double(size/2-2)));
                const double d=q-j,a=logmag[j-1],b=logmag[j],c=logmag[j+1];
                const double target=b+.5*d*(c-a)+.5*d*d*(a-2*b+c);
                gain=std::exp(std::clamp(target-logmag[k],-1.38629436112,1.38629436112));
            }
            // The harmonic line spacing changes with F0. A fixed-pulse-area
            // excitation has line amplitudes proportional to that spacing.
            // This deterministic gain law is independent of input level,
            // not normalization or dynamic gain control.
            // Use the conservative lower of constant pulse-area and
            // constant spectral-power-density laws. Independent of level.
            x[k]*=gain*densityGain;x[size-k]=std::conj(x[k]);
        }
        x[size/2]=0;
        fft(x,true);
        // Reject large excursions rather than limiting/normalizing output.
        double outPeak=0;
        for(const auto& v:x)outPeak=std::max(outPeak,std::abs(v.real()));
        // A sampled source peak is already a safe lower bound. Only scan
        // full-rate history if the inexpensive proof is insufficient.
        if(outPeak>sourcePeak)for(double p=std::ceil(source-period);p<=source;++p){
            double a=0;if(!read(p,a))return false;sourcePeak=std::max(sourcePeak,std::abs(a));
        }
        // Reject an envelope model whose reconstructed cycle peak is
        // incompatible with the source. No peak clipping or AGC.
        if(outPeak>sourcePeak)return false;
        for(unsigned i=0;i<size;++i)table[i]=static_cast<float>(x[i].real());
        return true;
    }
    static double sample(const Table& t,double phase) noexcept {
        const double p=(phase-std::floor(phase))*size;const auto i=static_cast<unsigned>(p);
        return t[i&(size-1)]+(t[(i+1)&(size-1)]-t[i&(size-1)])*(p-i);
    }
private:
    void fft(std::array<std::complex<double>,size>& x,bool inverse)const noexcept {
        for(unsigned i=1,j=0;i<size;++i){unsigned bit=size>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j)std::swap(x[i],x[j]);}
        for(unsigned len=2;len<=size;len*=2)for(unsigned i=0;i<size;i+=len)for(unsigned j=0;j<len/2;++j){
            const auto w=twiddle_[j*size/len];const auto u=x[i+j],v=x[i+j+len/2]*(inverse?std::conj(w):w);
            x[i+j]=u+v;x[i+j+len/2]=u-v;
        }
        if(inverse)for(auto& v:x)v/=size;
    }
    std::array<std::complex<double>,size/2> twiddle_{};
};
}
