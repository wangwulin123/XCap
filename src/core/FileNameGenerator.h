// 文件名生成（纯函数，时间与目录内容均外部注入，便于测试）（实施计划 T0.5）
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "ConfigModel.h"
#include "result.h"

namespace xcap {

struct DateTime {
  int year = 1970;
  int month = 1;
  int day = 1;
  int hour = 0;
  int minute = 0;
  int second = 0;
};

std::string FormatDateSuffix(const DateTime& time);   // 20260101_120000
std::string FormatSequenceSuffix(int number);         // 0001

// 前缀先清洗（非法字符/空/超长），再拼后缀与扩展名
std::string MakeDateFileName(std::string_view prefix, const DateTime& time, SaveFormat format);
std::string MakeSequenceFileName(std::string_view prefix, int number, SaveFormat format);

// 在已有文件名列表中找下一个可用的自增序号：
// 大小写不敏感；从 1 开始；已用满 9999 返回 0（调用方回退日期命名）；目录不可读（空列表）返回 1
int NextSequenceNumber(const std::vector<std::string>& existingNames, std::string_view prefix,
                       SaveFormat format);

}  // namespace xcap
