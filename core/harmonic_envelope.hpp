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
        for(unsigned i=0;i<size/2;++i){unsigned j=i,rev=0;for(unsigned b=1;b<size/2;b<<=1){rev=(rev<<1)|(j&1);j>>=1;}reverse_[i]=rev;}
    }
    template<class Read> bool build(double source,double period,double ratio,Read&& read,Table& table)const noexcept {
        if(period<120||std::abs(ratio-1)<.025)return false;
        std::array<std::complex<double>,size/2+1> x{};
        std::array<double,size> original{};
        double aa=0,bb=0,ab=0,sourcePeak=0;
        for(unsigned i=0;i<size;++i){
            const double p=source-period+period*i/size;double a=0,b=0;
            if(!read(p,a)||!read(p-period,b))return false;
            original[i]=a;sourcePeak=std::max(sourcePeak,std::abs(a));aa+=a*a;bb+=b*b;ab+=a*b;
        }
        if(aa<1e-14||bb<1e-14||ab<.975*std::sqrt(aa*bb)||aa/bb<.67||aa/bb>1.5)return false;
        forward(original,x);
        // Power-domain comparisons are algebraically equivalent to magnitude
        // tests. Avoid complex hypot/sqrt for every harmonic. Bounded
        // sanitized PCM and 128 samples keep all squares safely in range.
        std::array<double,size/2+1> power{},logmag{};
        double peak=0,total=0,top=0;
        for(unsigned k=1;k<size/2;++k){
            const double p=std::norm(x[k]);power[k]=p;peak=std::max(peak,p);total+=p;if(k>=size/3)top+=p;
        }
        if(peak<1e-20||total<=0||top>.015*total)return false;
        unsigned dense=0;
        for(unsigned k=1;k<size/2;++k)dense+=power[k]>(.035*.035)*peak;
        if(dense<5)return false;
        const double floorPower=peak*1e-10,logFloor=.5*std::log(floorPower);
        for(unsigned k=1;k<size/2;++k)logmag[k]=power[k]>floorPower?.5*std::log(power[k]):logFloor;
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
            if(q>=1&&q<=size/2-2&&power[k]>peak*1e-8){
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
            x[k]*=gain*densityGain;
        }
        x[size/2]=0;
        inverse(x,original);
        // Reject large excursions rather than limiting/normalizing output.
        double outPeak=0;
        for(const auto v:original)outPeak=std::max(outPeak,std::abs(v));
        // A sampled source peak is already a safe lower bound. Only scan
        // full-rate history if the inexpensive proof is insufficient.
        if(outPeak>sourcePeak)for(double p=std::ceil(source-period);p<=source;++p){
            double a=0;if(!read(p,a))return false;sourcePeak=std::max(sourcePeak,std::abs(a));
        }
        // Reject an envelope model whose reconstructed cycle peak is
        // incompatible with the source. No peak clipping or AGC.
        if(outPeak>sourcePeak)return false;
        for(unsigned i=0;i<size;++i)table[i]=static_cast<float>(original[i]);
        return true;
    }
    struct Index {unsigned i;double fraction;};
    // Synthesis interval already proves u in [0,1]. Compute the index
    // once for both grains and channels; no repeat floor/modulo.
    static Index index(double u) noexcept {
        const double p=u*size;const auto i=static_cast<unsigned>(p);
        return {i&(size-1),p-i};
    }
    static double sampleAt(const Table& t,Index p) noexcept {
        return t[p.i]+(t[(p.i+1)&(size-1)]-t[p.i])*p.fraction;
    }
    static double sample(const Table& t,double phase) noexcept {
        return sampleAt(t,index(phase-std::floor(phase)));
    }
private:
    using Complex=std::complex<double>;
    using Packed=std::array<Complex,size/2>;
    using Spectrum=std::array<Complex,size/2+1>;
    void fft(Packed& x,bool inverse)const noexcept {
        constexpr unsigned n=size/2;
        for(unsigned i=0;i<n;++i)if(i<reverse_[i])std::swap(x[i],x[reverse_[i]]);
        for(unsigned len=2;len<=n;len*=2)for(unsigned i=0;i<n;i+=len)for(unsigned j=0;j<len/2;++j){
            const auto w=twiddle_[j*size/len];const auto u=x[i+j],v=x[i+j+len/2]*(inverse?std::conj(w):w);
            x[i+j]=u+v;x[i+j+len/2]=u-v;
        }
        if(inverse)for(auto& v:x)v/=n;
    }
    void forward(const std::array<double,size>& signal,Spectrum& out)const noexcept {
        constexpr unsigned n=size/2;
        Packed z{};for(unsigned i=0;i<n;++i)z[i]={signal[2*i],signal[2*i+1]};
        fft(z,false);
        out[0]={z[0].real()+z[0].imag(),0};out[n]={z[0].real()-z[0].imag(),0};
        for(unsigned k=1;k<n;++k){
            const auto a=z[k],b=std::conj(z[n-k]);
            const auto even=(a+b)*.5,odd=(a-b)*Complex(0,-.5);
            out[k]=even+twiddle_[k]*odd;
        }
    }
    void inverse(const Spectrum& in,std::array<double,size>& signal)const noexcept {
        constexpr unsigned n=size/2;
        Packed z{};
        z[0]={(in[0].real()+in[n].real())*.5,(in[0].real()-in[n].real())*.5};
        for(unsigned k=1;k<n;++k){
            const auto a=in[k],b=std::conj(in[n-k]);
            const auto even=(a+b)*.5,odd=(a-b)*.5*std::conj(twiddle_[k]);
            z[k]=even+Complex(0,1)*odd;
        }
        fft(z,true);
        for(unsigned i=0;i<n;++i){signal[2*i]=z[i].real();signal[2*i+1]=z[i].imag();}
    }
    std::array<Complex,size/2> twiddle_{};
    std::array<unsigned,size/2> reverse_{};
};
}
