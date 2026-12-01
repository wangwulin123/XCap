#include "NccMatcher.h"

#include <algorithm>
#include <cmath>

namespace xcap {
namespace {

struct Candidate {
  int offset = -1;
  double score = -2.0;
};

// 二维采样统计：score、逐样本方差，以及「逐点几乎相等」的比例。
// 后者的用途：大面积纯色块 + 滚动条/网格线时 NCC 会被少量高对比离群点拉垮，
// 但绝大多数采样点其实逐点相同——用逐点一致率做兜底比行均值稳得多。
struct NccStats {
  double score = -2.0;
  double varianceA = 0.0;
  double varianceB = 0.0;
  double agreeRatio = 0.0;
  int count = 0;
};

// 判定「逐点相等」的灰度容差：网页纯色块受抗锯齿/亚像素影响会有 1~2 级抖动
constexpr double kAgreeTolerance = 8.0;

// 行剖面：把每行中央采样列取均值，滚动位移估计只需一维序列（O(rows) 而不是 O(rows×cols)）
std::vector<float> RowProfile(const GrayImage& gray, int x0, int width, int columnStep) {
  std::vector<float> profile(static_cast<size_t>(gray.height), 0.f);
  const int step = std::max(1, columnStep);
  for (int y = 0; y < gray.height; ++y) {
    int sum = 0;
    int count = 0;
    for (int x = 0; x < width; x += step) {
      sum += gray.At(x0 + x, y);
      ++count;
    }
    profile[static_cast<size_t>(y)] = count > 0 ? static_cast<float>(sum) / count : 0.f;
  }
  return profile;
}

double ProfileNcc(const std::vector<float>& a, int ay0, const std::vector<float>& b, int by0,
                  int rows, int rowStep) {
  const int step = std::max(1, rowStep);
  int count = 0;
  double sumA = 0.0;
  double sumB = 0.0;
  double sumAA = 0.0;
  double sumBB = 0.0;
  double sumAB = 0.0;
  for (int y = 0; y < rows; y += step) {
    const int ay = ay0 + y;
    const int by = by0 + y;
    if (ay < 0 || ay >= static_cast<int>(a.size()) || by < 0 || by >= static_cast<int>(b.size())) {
      return -2.0;
    }
    const double va = a[static_cast<size_t>(ay)];
    const double vb = b[static_cast<size_t>(by)];
    sumA += va;
    sumB += vb;
    sumAA += va * va;
    sumBB += vb * vb;
    sumAB += va * vb;
    ++count;
  }
  if (count < 4) {
    return -2.0;
  }
  const double n = static_cast<double>(count);
  const double cov = n * sumAB - sumA * sumB;
  const double varA = n * sumAA - sumA * sumA;
  const double varB = n * sumBB - sumB * sumB;
  if (varA <= 1e-9 || varB <= 1e-9) {
    return (varA <= 1e-9 && varB <= 1e-9 && std::abs(sumA - sumB) < 1.0) ? 1.0 : 0.0;
  }
  return cov / std::sqrt(varA * varB);
}

// 二维采样统计：score 与两帧各自的逐样本方差（灰度级²）。
// 方差小＝画面近乎纯色，此时 NCC 分母趋零、没有判别力，需要另一条兜底口径。
NccStats NccSampleStats(const GrayImage& a, int ax0, int ay0, const GrayImage& b, int bx0, int by0,
                        int w, int rows, int rowStep, int colStep) {
  const int rs = std::max(1, rowStep);
  const int cs = std::max(1, colStep);
  NccStats stats;
  int count = 0;
  int agree = 0;
  double sumA = 0.0;
  double sumB = 0.0;
  double sumAA = 0.0;
  double sumBB = 0.0;
  double sumAB = 0.0;
  for (int y = 0; y < rows; y += rs) {
    const int ay = ay0 + y;
    const int by = by0 + y;
    if (ay < 0 || ay >= a.height || by < 0 || by >= b.height) {
      return NccStats{};
    }
    for (int x = 0; x < w; x += cs) {
      const int ax = ax0 + x;
      const int bx = bx0 + x;
      if (ax < 0 || ax >= a.width || bx < 0 || bx >= b.width) {
        return NccStats{};
      }
      const double va = a.At(ax, ay);
      const double vb = b.At(bx, by);
      sumA += va;
      sumB += vb;
      sumAA += va * va;
      sumBB += vb * vb;
      sumAB += va * vb;
      if (std::abs(va - vb) <= kAgreeTolerance) {
        ++agree;
      }
      ++count;
    }
  }
  if (count < 4) {
    return NccStats{};
  }
  const double n = static_cast<double>(count);
  const double cov = n * sumAB - sumA * sumB;
  const double varA = n * sumAA - sumA * sumA;
  const double varB = n * sumBB - sumB * sumB;
  stats.count = count;
  stats.agreeRatio = static_cast<double>(agree) / n;
  stats.varianceA = varA / (n * n);  // 逐样本方差
  stats.varianceB = varB / (n * n);
  if (varA <= 1e-9 || varB <= 1e-9) {
    // 各自几乎没有变化：两帧都近似纯色时视为完全相同
    stats.score = (varA <= 1e-9 && varB <= 1e-9 && std::abs(sumA - sumB) < 1.0) ? 1.0 : 0.0;
    return stats;
  }
  stats.score = cov / std::sqrt(varA * varB);
  return stats;
}

}  // namespace

uint8_t LumaOf(uint32_t bgra) {
  const uint32_t b = bgra & 0xFFu;
  const uint32_t g = (bgra >> 8) & 0xFFu;
  const uint32_t r = (bgra >> 16) & 0xFFu;
  return static_cast<uint8_t>((299u * r + 587u * g + 114u * b + 500u) / 1000u);
}

GrayImage ToGray(const Bitmap& bitmap, int scale) {
  GrayImage gray;
  if (!bitmap.Valid()) {
    return gray;
  }
  const int step = scale >= 2 ? 2 : 1;
  gray.scale = step;
  gray.width = bitmap.width / step;
  gray.height = bitmap.height / step;
  gray.pixels.assign(static_cast<size_t>(gray.width) * gray.height, 0);
  for (int y = 0; y < gray.height; ++y) {
    for (int x = 0; x < gray.width; ++x) {
      if (step == 1) {
        gray.pixels[static_cast<size_t>(y) * gray.width + x] =
            LumaOf(bitmap.pixels[static_cast<size_t>(y) * bitmap.width + x]);
        continue;
      }
      uint32_t sum = 0;
      for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
          sum += LumaOf(bitmap.pixels[static_cast<size_t>(y * 2 + dy) * bitmap.width +
                                      static_cast<size_t>(x * 2 + dx)]);
        }
      }
      gray.pixels[static_cast<size_t>(y) * gray.width + x] = static_cast<uint8_t>(sum / 4);
    }
  }
  return gray;
}

// 只转中央采样带：拼接从不看两侧 20%（滚动条/悬浮广告），整幅转灰度是纯浪费。
// 返回图的宽度即带内宽度，调用方用 x0=0 取采样
static GrayImage ToGrayBand(const Bitmap& bitmap, int x0, int width, int scale) {
  GrayImage gray;
  if (!bitmap.Valid() || width <= 0 || x0 < 0 || x0 + width > bitmap.width) {
    return gray;
  }
  const int step = scale >= 2 ? 2 : 1;
  gray.scale = step;
  gray.width = width / step;
  gray.height = bitmap.height / step;
  if (gray.width <= 0 || gray.height <= 0) {
    return gray;
  }
  gray.pixels.assign(static_cast<size_t>(gray.width) * gray.height, 0);
  for (int y = 0; y < gray.height; ++y) {
    for (int x = 0; x < gray.width; ++x) {
      if (step == 1) {
        gray.pixels[static_cast<size_t>(y) * gray.width + x] =
            LumaOf(bitmap.pixels[static_cast<size_t>(y) * bitmap.width + x0 + x]);
        continue;
      }
      uint32_t sum = 0;
      for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
          sum += LumaOf(bitmap.pixels[static_cast<size_t>(y * 2 + dy) * bitmap.width + x0 + x * 2 +
                                      dx]);
        }
      }
      gray.pixels[static_cast<size_t>(y) * gray.width + x] = static_cast<uint8_t>(sum / 4);
    }
  }
  return gray;
}

double NccScore(const GrayImage& a, int ax0, int ay0, const GrayImage& b, int bx0, int by0,                int w, int rows, int rowStep, int colStep) {
  return NccSampleStats(a, ax0, ay0, b, bx0, by0, w, rows, rowStep, colStep).score;
}

MatchOutcome MatchVerticalShift(const Bitmap& prev, const Bitmap& next,
                                const MatchConfig& config) {
  MatchOutcome outcome;
  if (!prev.Valid() || !next.Valid() || prev.width != next.width) {
    return outcome;
  }
  const int width = prev.width;
  const int sticky = std::clamp(config.stickyHeaderPx, 0, next.height / 2);
  const int maxByRatio = prev.height * std::clamp(config.maxSearchPermille, 100, 1000) / 1000;
  const int maxOffset = std::min(prev.height - config.minOverlapRows, maxByRatio);
  if (maxOffset < 0) {
    return outcome;
  }
  // 只用中央 60% 列：避开滚动条与右侧悬浮广告（技术方案 §7.2）。
  // 灰度也只转这一段，整幅转换在 1080p 下纯属浪费
  const int bandWidth = std::max(8, width * 6 / 10);
  const int bandX = (width - bandWidth) / 2;
  const GrayImage grayPrev = ToGrayBand(prev, bandX, bandWidth, 1);
  const GrayImage grayNext = ToGrayBand(next, bandX, bandWidth, 1);
  if (grayPrev.width <= 0 || grayNext.width <= 0) {
    return outcome;
  }
  const int grayWidth = grayPrev.width;
  const std::vector<float> profilePrev = RowProfile(grayPrev, 0, grayWidth, config.coarseColumnStep);
  const std::vector<float> profileNext = RowProfile(grayNext, 0, grayWidth, config.coarseColumnStep);

  auto overlapAt = [&](int offset) -> int {
    return std::min(next.height, prev.height - offset) - sticky;
  };

  // 一维剖面粗筛：按 step 步长扫一遍候选位移，只保留前 3 名。
  // 金字塔层与全分辨率层共用这段逻辑，只是输入剖面与 sticky 不同
  const auto coarseSearch = [&](const std::vector<float>& pp, const std::vector<float>& pn,
                                int stickyRows, int limit, int step) {
    std::vector<Candidate> coarse;
    for (int offset = 0; offset <= limit; offset += std::max(1, step)) {
      const int overlap =
          std::min(static_cast<int>(pn.size()), static_cast<int>(pp.size()) - offset) - stickyRows;
      if (overlap < config.minOverlapRows) {
        continue;
      }
      const double score =
          ProfileNcc(pp, offset + stickyRows, pn, stickyRows, overlap, config.coarseRowStep);
      if (score <= -2.0) {
        continue;
      }
      coarse.push_back(Candidate{offset, score});
    }
    std::sort(coarse.begin(), coarse.end(), [](const Candidate& a, const Candidate& b) {
      // 同分时取更小位移：重复内容（粘性头/等距色块）会在多个位移上同分，
      // 位移越大丢掉的真实内容越多，必须固定选最小的那个，避免结果随排序抖动
      if (std::abs(a.score - b.score) < 1e-9) {
        return a.offset < b.offset;
      }
      return a.score > b.score;
    });
    if (coarse.size() > 3) {
      coarse.resize(3);
    }
    return coarse;
  };

  // 精配：候选附近 1px 步长（原分辨率剖面）
  const auto refine = [&](const std::vector<Candidate>& coarse, int radius) {
    std::vector<Candidate> refined;
    for (const Candidate& candidate : coarse) {
      Candidate best = candidate;
      const int from = std::max(0, candidate.offset - radius);
      const int to = std::min(maxOffset, candidate.offset + radius);
      for (int offset = from; offset <= to; ++offset) {
        const int overlap = overlapAt(offset);
        if (overlap < config.minOverlapRows) {
          continue;
        }
        const double score =
            ProfileNcc(profilePrev, offset + sticky, profileNext, sticky, overlap, 1);
        if (score > best.score) {
          best = Candidate{offset, score};
        }
      }
      refined.push_back(best);
    }
    std::sort(refined.begin(), refined.end(), [](const Candidate& a, const Candidate& b) {
      if (std::abs(a.score - b.score) < 1e-9) {
        return a.offset < b.offset;
      }
      return a.score > b.score;
    });
    return refined;
  };

  struct Verified {
    Candidate candidate;
    double agreeRatio = 0.0;
  };
  // 二维 NCC 核验：取候选里得分最高的，同时记下它的逐点一致率
  const auto verify = [&](const std::vector<Candidate>& refined) {
    Verified verified;
    for (const Candidate& candidate : refined) {
      const int overlap = overlapAt(candidate.offset);
      const NccStats stats = NccSampleStats(grayPrev, 0, candidate.offset + sticky, grayNext, 0,
                                            sticky, grayWidth, overlap, config.fineRowStep,
                                            config.fineColumnStep);
      const bool better = stats.score > verified.candidate.score + 1e-9 ||
                          (std::abs(stats.score - verified.candidate.score) <= 1e-9 &&
                           (verified.candidate.offset < 0 || candidate.offset < verified.candidate.offset));
      if (better) {
        verified = Verified{Candidate{candidate.offset, stats.score}, stats.agreeRatio};
      }
      if (stats.score >= config.threshold) {
        break;
      }
    }
    return verified;
  };
  const auto passes = [&](const Verified& verified) {
    return verified.candidate.score >= config.threshold ||
           verified.agreeRatio >= config.minAgreeRatio;
  };

  // 步骤 1：1/2 金字塔粗筛（抗噪 + 候选搜索量降到 1/4）
  bool usedPyramid = false;
  std::vector<Candidate> coarse;
  if (config.usePyramid && prev.width >= 32 && prev.height >= 128) {
    const GrayImage halfPrev = ToGrayBand(prev, bandX, bandWidth, 2);
    const GrayImage halfNext = ToGrayBand(next, bandX, bandWidth, 2);
    if (halfPrev.width <= 0 || halfNext.width <= 0) {
      return outcome;
    }
    const int halfSticky = sticky / 2;
    const std::vector<float> halfProfilePrev =
        RowProfile(halfPrev, 0, halfPrev.width, config.coarseColumnStep);
    const std::vector<float> halfProfileNext =
        RowProfile(halfNext, 0, halfNext.width, config.coarseColumnStep);
    const std::vector<Candidate> halfCoarse = coarseSearch(
        halfProfilePrev, halfProfileNext, halfSticky, maxOffset / 2, config.coarseStep);
    // 半分辨率位移换回原分辨率；量化误差由精配半径覆盖（2×粗筛步长）
    for (const Candidate& candidate : halfCoarse) {
      coarse.push_back(Candidate{candidate.offset * 2, candidate.score});
    }
    usedPyramid = !coarse.empty();
  }
  if (!usedPyramid) {
    coarse = coarseSearch(profilePrev, profileNext, sticky, maxOffset, config.coarseStep);
  }
  if (coarse.empty()) {
    return outcome;
  }

  const int radius = usedPyramid ? std::max(config.fineRadius, config.coarseStep * 2)
                                 : config.fineRadius;
  Verified verified = verify(refine(coarse, radius));

  // 步骤 3：金字塔没拼上时换原分辨率重试一次（宁可多算一遍，也不要错拼）
  if (usedPyramid && !passes(verified)) {
    const std::vector<Candidate> fullCoarse =
        coarseSearch(profilePrev, profileNext, sticky, maxOffset, config.coarseStep);
    const Verified retry = verify(refine(fullCoarse, config.fineRadius));
    if (passes(retry) || retry.candidate.score > verified.candidate.score) {
      verified = retry;
    }
  }
  if (verified.candidate.offset < 0) {
    return outcome;
  }
  const int overlap = overlapAt(verified.candidate.offset);
  outcome.offset = verified.candidate.offset;
  outcome.score = verified.candidate.score;
  // 用行剖面算平均差：纵向网格线/滚动条这类「横移」噪声会被列平均摊平，
  // 纯色页面（NCC 方差小）也能靠「逐行几乎相同」判定为匹配
  double profileDiff = 255.0;
  {
    double sum = 0.0;
    int count = 0;
    for (int y = 0; y < overlap; ++y) {
      const int ay = verified.candidate.offset + sticky + y;
      const int by = sticky + y;
      if (ay < 0 || ay >= static_cast<int>(profilePrev.size()) || by < 0 ||
          by >= static_cast<int>(profileNext.size())) {
        break;
      }
      sum += std::abs(profilePrev[static_cast<size_t>(ay)] - profileNext[static_cast<size_t>(by)]);
      ++count;
    }
    if (count > 0) {
      profileDiff = sum / count;
    }
  }
  outcome.meanAbsDiff = profileDiff;
  // 兜底口径：NCC 被少量高对比离群点（网格线、滚动条、浮层）拉垮时，
  // 只要绝大多数采样点逐点相同且行均值也几乎一致，就仍判为同一段内容；
  // 反过来「行均值相同但画面完全不同」的一致率会接近 0，不会被误放行
  outcome.matched = verified.candidate.score >= config.threshold ||
                    (verified.agreeRatio >= config.minAgreeRatio &&
                     outcome.meanAbsDiff <= config.maxMeanAbsDiff);
  return outcome;
}

}  // namespace xcap
