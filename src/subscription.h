// 订阅：内容解码、流量信息解析、展示用格式化（纯逻辑，不碰网络，便于单测）
#pragma once
#include <string>

#include "model.h"

namespace subscription {

/** 把订阅响应体还原成「一行一条分享链接」的文本。
 *  支持明文链接列表和整体 base64（标准/url-safe，可带换行）。失败时 err 写明原因 */
bool decodeBody(const std::string& body, std::string& linksText, std::string& err);

/** 解析 subscription-userinfo 头：upload=1; download=2; total=3; expire=4 */
void parseUserInfo(const std::string& header, Subscription& sub);

/** 解析 profile-title 头（可能是 "base64:xxxx"） */
std::string parseProfileTitle(const std::string& header);

/** 从 URL 猜一个默认名字（取主机名） */
std::string nameFromUrl(const std::string& url);

/** 1.23 GB 这类 */
std::string formatBytes(long long bytes);
/** unix 秒 -> 本地时间 "2026-12-08 15:04"；0 返回空串 */
std::string formatTime(long long unixSec);

}  // namespace subscription
