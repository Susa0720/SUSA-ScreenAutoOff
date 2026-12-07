#pragma once

// 开机自启：写 HKCU\Software\Microsoft\Windows\CurrentVersion\Run
// 值名 ScreenAutoOff，命令 "<exe>" --startup
namespace AutoStart {

bool IsEnabled();
bool SetEnabled(bool on);

// 已启用时按当前 exe 位置重写一遍（exe 被挪走后，下次启动自动纠正旧路径）
void RefreshPathIfEnabled();

}  // namespace AutoStart
