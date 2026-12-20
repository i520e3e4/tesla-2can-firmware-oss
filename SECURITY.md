# 安全问题报告

如果问题可能影响车辆控制、设备访问权限、固件更新或用户隐私，请通过 GitHub 的 [私密漏洞报告入口](https://github.com/szkeyang/tesla-2can-firmware-oss/security/advisories/new) 联系维护者。修复公开前，请勿在公开 Issue、PR 或评论中披露可复现漏洞的细节。

报告中请注明以下信息。

- GitHub Release 版本或提交号、板卡型号和受影响的功能。首发版 v1.0.0 的设备界面显示 v3.30.3，请同时说明固件来源。
- 预期行为、实际行为、影响范围和已知触发条件。
- 如已有离线或隔离台架复现记录，可附最小化、脱敏后的证据。请勿为复现问题进行道路测试或连接真实车辆发送控制帧。

请移除 VIN、车牌、位置、无线密码、配对信息和访问令牌。请勿上传完整 Flash 备份、NVS 分区或原始车辆日志。

普通功能建议和不涉及安全的缺陷可提交到 [Issues](https://github.com/szkeyang/tesla-2can-firmware-oss/issues)。
