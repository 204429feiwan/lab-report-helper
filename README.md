# Lab Report Helper

Qt/C++ 桌面工具，用于辅助解析、评审和安全写回 DOCX 实验报告。

## 功能

- DOCX 解析与写回、分章节评审
- AI 实验报告辅助处理与网络异常提示
- 安全保存、中文路径支持、异常 DOCX 受控处理

## 环境与构建

Windows、Qt 6.x、MinGW GCC、CMake，以及 CLion 或 Qt Creator。请根据本机 Qt、MinGW 与 CMake 安装位置配置 IDE Toolchain。

使用 CMake 配置后构建目标 `SCJ_design_for_labbaogao` 并运行。

## 配置与验证

AI 配置仅在运行时提供，不应写入源码。GUI、DOCX 处理、异常路径与安全写回已完成验证。