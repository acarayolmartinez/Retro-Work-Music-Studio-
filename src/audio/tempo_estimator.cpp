#include "rms/audio/tempo_estimator.h"
#include "rms/audio/audio_analyzer.h"
#include "rms/audio/beat_interval_analyzer.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>
namespace rms { namespace audio { namespace {
void validate_range(double lo,double hi) {
 if(!std::isfinite(lo)||!std::isfinite(hi)||lo<=0.0||hi<lo)
  throw std::invalid_argument("Invalid BPM range.");
}
double median(std::vector<double> v) {
 if(v.empty()) return 0.0; std::sort(v.begin(),v.end());
 const std::size_t m=v.size()/2;
 return v.size()%2==0?(v[m-1]+v[m])/2.0:v[m];
}
double clamp01(double x){return std::max(0.0,std::min(1.0,x));}
double choose_tempo(double b,double lo,double hi) {
 if(b>=lo&&b<=hi)return b;
 if(b/2>=lo&&b/2<=hi)return b/2;
 if(b*2>=lo&&b*2<=hi)return b*2;
 return 0.0;
}
}
TempoEstimate TempoEstimator::estimate(const std::vector<Transient>& ts,
 std::uint32_t rate,double lo,double hi) {
 validate_range(lo,hi);
 const std::vector<double> intervals=BeatIntervalAnalyzer::intervals_seconds(ts,rate);
 if(intervals.empty())return TempoEstimate();
 const double typical=median(intervals); if(typical<=0)return TempoEstimate();
 const double bpm=choose_tempo(60.0/typical,lo,hi); if(bpm==0)return TempoEstimate();
 std::vector<double> dev; for(std::size_t i=0;i<intervals.size();++i)
  dev.push_back(std::fabs(intervals[i]-typical));
 return TempoEstimate(bpm,clamp01(1.0-1.4826*median(dev)/typical));
}
TempoEstimate TempoEstimator::estimate(const AudioBuffer& buffer,double lo,double hi) {
 validate_range(lo,hi);
 const std::uint32_t rate=buffer.sample_rate();
 if(rate==0||buffer.frame_count()==0)return TempoEstimate();
 const std::size_t hop=std::max<std::size_t>(1,rate/50);
 const std::vector<float> env=AudioAnalyzer::rms_envelope(buffer,hop);
 if(env.size()<100)return TempoEstimate();
 std::vector<double> novelty(env.size(),0.0); double mean=0.0;
 for(std::size_t i=1;i<env.size();++i){
  novelty[i]=std::max(0.0,static_cast<double>(env[i])-env[i-1]); mean+=novelty[i];
 }
 mean/=novelty.size(); double energy=0.0;
 for(std::size_t i=0;i<novelty.size();++i){novelty[i]-=mean;energy+=novelty[i]*novelty[i];}
 if(energy<1e-12)return TempoEstimate();
 const double hop_seconds=static_cast<double>(hop)/rate;
 const std::size_t min_lag=std::max<std::size_t>(1,static_cast<std::size_t>(std::floor(60.0/(hi*hop_seconds))));
 const std::size_t max_lag=std::min<std::size_t>(novelty.size()/2,static_cast<std::size_t>(std::ceil(60.0/(lo*hop_seconds))));
 if(max_lag<=min_lag)return TempoEstimate();
 double best=-1.0,sum=0.0; std::size_t best_lag=0,count_scores=0;
 for(std::size_t lag=min_lag;lag<=max_lag;++lag){
  double cross=0.0,a=0.0,b=0.0; const std::size_t n=novelty.size()-lag;
  for(std::size_t i=0;i<n;++i){cross+=novelty[i]*novelty[i+lag];a+=novelty[i]*novelty[i];b+=novelty[i+lag]*novelty[i+lag];}
  const double den=std::sqrt(a*b); const double score=den>1e-12?cross/den:0.0;
  sum+=score;++count_scores;if(score>best){best=score;best_lag=lag;}
 }
 if(!best_lag)return TempoEstimate();
 const double average=sum/count_scores;
 const double confidence=clamp01((best-std::max(0.0,average))*1.8);
 return TempoEstimate(60.0/(best_lag*hop_seconds),confidence);
}
double TempoEstimator::estimate_bpm(const std::vector<Transient>& ts,
 std::uint32_t rate,double lo,double hi) {
 return estimate(ts,rate,lo,hi).bpm;
}
} }
