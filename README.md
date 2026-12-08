# DivingMap

DivingMap 用于标记到访过的潜点，并发布附带照片的游记。

## 启动

运行环境需要 Docker、SCons、CMake 和 Node.js，详见 [backend/README.md](backend/README.md)。

```bash
./start.sh            # 启动数据库、对象存储、后端和前端，随后打开 http://localhost:5173
./start.sh --no-seed  # 同上，但不导入内置的 51 个真实潜点及其照片
./start.sh --share    # 同上，并允许 Tailscale 网络内的其他成员访问
./start.sh --video    # 同上，并将可选的视频模块编译进后端（需要 ffmpeg），游记中可上传视频
```

`--share` 要求本机已连接 Tailscale，启动后脚本会输出供其他成员访问的地址（`http://100.x.y.z:5173`）。
数据库和对象存储使用的是开发环境密码，同一网络内的成员可以直接连接，因此仅应向可信任的对象分享。

按 Ctrl-C 可停止后端和前端；数据库和对象存储的容器将继续运行，需使用 `docker compose stop` 停止。

## 静态代码检查（CI）

向任意分支推送提交时，将自动运行静态检查（[.github/workflows/static-check.yml](.github/workflows/static-check.yml)）。检查分为三项，相互独立：

| 检查 | 内容 |
|---|---|
| Backend | 使用 clang-tidy 检查后端全部 C++ 源码和测试（含视频模块），规则见 [backend/.clang-tidy](backend/.clang-tidy) |
| Frontend | TypeScript 严格模式的类型检查（`npm run typecheck`），随后进行 ESLint 检查（`npm run lint`，规则见 [frontend/eslint.config.js](frontend/eslint.config.js)） |
| Scripts | shell 脚本的语法检查和 shellcheck，Python 脚本的语法检查 |

三项检查调用同一个脚本，该脚本也可在本地直接运行，结果与 CI 一致：

```bash
ci/static_check.sh            # 运行全部检查
ci/static_check.sh backend    # 仅检查后端；也可指定 frontend 或 scripts
```

处理规则如下：

- 本地缺少某个工具（clang-tidy、shellcheck）时，对应的检查将被跳过，并提示安装方法；在 CI 中缺少工具则直接判为失败。
- 后端检查出现任何一条发现均判为失败。确认为误报时，在该行添加 `// NOLINT(检查名)` 并注明原因；
  某一类检查整体不适用时，在 `backend/.clang-tidy` 中将其关闭并注明原因。
- 前端的 ESLint 检查同样如此：任何一条发现（包括警告）均判为失败，规则的取舍记录在 `frontend/eslint.config.js` 中。

CI 首次运行需要编译全部第三方依赖（约 20 分钟），此后从缓存恢复，仅需数分钟。

### CodeQL

工作流 [.github/workflows/codeql.yml](.github/workflows/codeql.yml) 在每次推送提交时运行 GitHub 的 CodeQL，
分析 C++、TypeScript、Python 以及工作流文件本身，侧重于安全问题（注入、路径穿越、不安全的数据流等）。

CodeQL 的发现**不会导致该次运行失败**，而是列在仓库的 Security → Code scanning 页面中，需在该页面查看和处理。

CodeQL 仅对公开仓库免费。仓库改为私有后，应删除此工作流，或购买 GitHub Code Security。

## 发布（Release）

推送以 `v` 开头的 tag 后，将自动以 release 模式编译后端并发布（[.github/workflows/release.yml](.github/workflows/release.yml)）：

```bash
git tag v0.1.0
git push origin v0.1.0
```

工作流完成后，仓库的 Releases 页面将出现该版本，并附带以下两个文件：

| 文件 | 内容 |
|---|---|
| `divingmap-server-<tag>-linux-x86_64.tar.gz` | 后端可执行文件 `divingmap-server`（Linux x86_64，已去除调试符号） |
| `divingmap-server-<tag>-linux-x86_64.tar.gz.sha256` | 校验和，可使用 `sha256sum -c` 核对 |

说明：

- 发布前会先运行单元测试，测试未通过时不予发布。
- 第三方库全部静态链接，运行时仅依赖系统的 glibc 和 libstdc++（Ubuntu 24.04 或版本不低于它的发行版）。
- 发布的版本包含视频模块，运行环境中须安装 `ffmpeg` 和 `ffprobe`，否则程序在启动时报错并退出。
  如不需要该依赖，可将工作流中的 `SCONS_OPTIONS` 改为 `build=release video=0`。
- 仅发布后端；前端需自行执行 `npm run build`，并部署 `frontend/dist`。
- 推送 tag 不会再次触发静态检查和 CodeQL，因为对应的提交在推送时已经过检查。
