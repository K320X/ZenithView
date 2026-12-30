#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <random>
#include <vector>

namespace AudioView {
enum class Repeat { Off, All, One };

// Indices refer to the current folder snapshot. The user-visible order stays intact.
struct Queue {
    Repeat repeat=Repeat::Off;
    bool shuffle=false;
    size_t count=0,current=0;
    std::vector<size_t> history,next;

    void Refill(bool initial) {
        // Browsing photos and videos should not construct or seed a music RNG.
        static thread_local std::mt19937 rng{std::random_device{}()};
        next.clear();
        for(size_t i=0;i<count;++i) if(!initial||i!=current) next.push_back(i);
        std::shuffle(next.begin(),next.end(),rng);
        if(next.size()>1&&next.back()==current)
            std::swap(next.back(),next[std::uniform_int_distribution<size_t>(0,next.size()-2)(rng)]);
    }
    void Reset(size_t n,size_t at) {
        count=n;current=at;history.clear();next.clear();
        if(shuffle)Refill(true);
    }
    void Mix() { shuffle=!shuffle;Reset(count,current); }
    void Cycle(){repeat=repeat==Repeat::Off?Repeat::All:repeat==Repeat::All?Repeat::One:Repeat::Off;}
    void Remember() {
        history.push_back(current);
        if(history.size()>count*2)history.erase(history.begin());
    }
    void Pick(size_t i) {
        if(i>=count||i==current)return;
        if(shuffle) {
            Remember();
            std::erase(next,i);
        }
        current=i;
    }
    void Reorder(size_t from,size_t to) {
        auto apply=[=](size_t& i){
            if(i==from)i=to;
            else if(from<i&&i<=to)--i;
            else if(to<=i&&i<from)++i;
        };
        apply(current);
        for(auto& i:history)apply(i);
        for(auto& i:next)apply(i);
    }
    // A natural end may stop. A manual skip always takes precedence over repeat-one.
    bool Advance(int direction,bool automatic) {
        if(!count||current>=count)return false;
        if(automatic&&repeat==Repeat::One)return true;
        if(automatic&&repeat==Repeat::Off&&(shuffle?next.empty():current+1==count))return false;
        if(!shuffle)current=direction<0?(current+count-1)%count:(current+1)%count;
        else if(direction<0){
            if(!history.empty()){
                next.push_back(current);current=history.back();history.pop_back();
            }
        }else{
            if(next.empty())Refill(false);
            Remember();current=next.back();next.pop_back();
        }
        return true;
    }
};

// The same normalized, integrated velocity as the approved player mockup.
// 400 ms, final 300 ms logarithmic braking at 8.3, 75% rounding.
struct ListMotion {
    double value=0,from=0,to=0;
    ULONGLONG start=0;
    double duration=0;
    bool Moving()const{return value!=to;}
    static double Curve(double t){
        static const auto samples=[]{
            std::array<double,401> d{};
            const auto v=[](double ms){
                if(ms<60)return ms/60;
                if(ms<=100)return 1.;
                if(ms>=400)return 0.;
                const double u=(ms-100)/300;
                auto edge=[](double x,double w){return x*(x/w)*(2-x/w);};
                const double s=u<.25?edge(u,.25):u>.5?1-edge(1-u,.5):u;
                return 1-std::log1p(std::expm1(8.3)*s)/8.3;
            };
            for(int i=1;i<=400;++i)d[i]=d[i-1]+(v(i-1)+4*v(i-.5)+v(i))/6;
            const auto total=d.back();for(auto& x:d)x/=total;
            return d;
        }();
        const double x=std::clamp(t,0.,1.)*400;
        const int i=(std::min)(399,int(x));
        return std::lerp(samples[i],samples[i+1],x-i);
    }
    void Tick(ULONGLONG now){
        if(!Moving())return;
        double elapsed=now>start?double(now-start):0.;
        value=elapsed>=duration?to:std::lerp(from,to,Curve(elapsed/duration));
    }
    void Aim(bool open,ULONGLONG now){
        Tick(now);from=value;to=open?1.:0.;start=now;duration=400*std::abs(to-value);
    }
};
}
