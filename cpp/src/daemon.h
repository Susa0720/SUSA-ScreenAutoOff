#pragma once

// 守护进程：常驻托盘，无窗口，负责引擎与配置重载。
// 设置界面是另一个进程（--settings），关掉即退出、内存归还系统。

// 在当前进程里跑守护循环（阻塞）。已有守护在跑时立即返回 0。
int  RunDaemon();

// 是否已有守护进程在跑
bool IsDaemonRunning();

// 启动设置窗口进程（--settings），失败返回 false
bool StartSettingsProcess();

// 让守护进程退出（设置进程在"关闭时退出"模式下用）
void RequestDaemonQuit();
