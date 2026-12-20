# 参与贡献

欢迎改进文档、测试和固件。提交前请先搜索已有 Issue。涉及安全或隐私的问题请按 [安全报告指南](SECURITY.md) 私下提交。

## 提交改动

1. Fork 仓库，从最新的 `main` 创建工作分支。每个 PR 集中解决一个问题。
2. 修改固件时补充相应的回归测试。修改设备网页时编辑根目录的 `dashboard_source.html`，安装 `tools/requirements-dashboard.txt` 中的依赖后运行 `python3 tools/build_dashboard.py`，检查生成的 `index_html.h`。
3. 向 `main` 提交 Pull Request，说明改动目的、影响的板卡、验证步骤和结果。界面改动可附脱敏截图。
4. 等待 [GitHub Actions](.github/workflows/build.yml) 中的 `host-tests` 和 `build` 均通过。前者运行选定的 C++ 和 Python 测试，后者编译 ESP32-S3 固件。

## 验证和隐私

涉及 CAN 的改动请说明是否发送帧、上电默认行为、信号过期和异常时的处理。分别注明离线测试、隔离台架验证和未验证的部分。请勿在公共道路测试。

请勿提交个人车辆数据、原始抓包、密钥、设备备份或编译产物。引用第三方代码或资源时请标明来源、许可证并保留原有声明。固件采用 [GPL-3.0](LICENSE.txt)，字体授权见 [OFL](fonts/OFL.txt)。
