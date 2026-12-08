# DivingMap 后端

后端使用 C++20 和 [Drogon](https://drogon.org) 编写，以 SCons 构建，第三方依赖由 vcpkg 管理。

## 环境准备

需要以下工具：支持 C++20 的编译器（Xcode 15+ / GCC 11+ / Clang 14+）、SCons、CMake（vcpkg 编译依赖时使用）和 Docker。

```bash
brew install scons cmake
scons                           # 首次运行会先编译 Drogon、libpq 等第三方依赖，
```

第三方依赖无需单独安装：每次运行 `scons` 时，vcpkg 都会检查依赖是否齐全，仅编译缺失的部分。
vcpkg 本身尚未安装时，构建脚本也会自动完成准备。

## 构建与运行

推荐使用仓库根目录的启动脚本。该脚本依次启动容器、执行迁移、安装依赖，随后编译并启动后端和前端：

```bash
./start.sh                      # 默认导入真实潜点和照片，全部选项见 --help
```

脚本中各步骤也可手动执行：

```bash
docker compose up -d            # 在仓库根目录执行，启动 PostGIS 和对象存储（SeaweedFS）
docker compose run --rm --build migrate up
scons                           # 产物：build/debug/divingmap-server
./build/debug/divingmap-server
curl localhost:8080/api/health
```

导入 51 个真实潜点及其英文简介（可选，可重复执行）。坐标和简介取自英文维基百科，
每篇简介的末尾附有条目地址：

```bash
docker compose exec -T db psql -U divingmap -d divingmap < backend/db/seed.sql
```

为其中 40 个潜点的简介添加照片（可选，可重复执行）。脚本从维基共享资源下载自由许可的照片，
上传至本地对象存储，并在简介末尾注明作者和许可证。该脚本需要联网，在仓库根目录运行：

```bash
python3 backend/scripts/seed_photos.py
```

其他命令：`scons build=release`、`scons test`、`scons -c`、`scons video=1`（见下文"视频模块"）、
`scons deps=0`（跳过依赖检查）。

### 指定编译器

> **建议在编译时显式给出编译器的完整路径**，而不依赖系统默认值或 `PATH` 中的名称。
>
> ```bash
> scons cxx=/opt/homebrew/bin/g++-16 cc=/opt/homebrew/bin/gcc-16
> scons cxx=/usr/bin/clang++ cc=/usr/bin/clang
> ```
>
> 原因：编译器会原样写入提供给 vcpkg 的工具链文件，第三方依赖和本项目的代码均依据该字符串查找编译器。
> 只给出名称（如 `g++-16`）时，实际使用的程序取决于当时的 `PATH`，更换终端或机器后可能指向另一个版本；
> 给出完整路径则不存在歧义。

编译器既可通过参数指定，也可通过环境变量指定，参数优先：

```bash
scons cxx=/opt/homebrew/bin/g++-16
CXX=/opt/homebrew/bin/g++-16 scons
```

- **`cc` 可以省略**：省略时根据 `cxx` 的名称推断（`g++-16` → `gcc-16`，`clang++` → `clang`，目录不变）。推断结果不正确时，再通过 `cc=` 或 `CC` 指定。
- **构建开始时即显示所用的编译器**，并确认其可以运行；名称或路径有误时在此处报错，而不是在依赖编译过程中才发现：

  ```text
  ---- DivingMap backend: build configuration ----
    build type     : debug
    host           : Darwin 24.5.0 arm64
    C++ compiler   : /opt/homebrew/bin/g++-16
                     g++-16 (Homebrew GCC 16.2.0) 16.2.0
    C compiler     : /opt/homebrew/bin/gcc-16
                     gcc-16 (Homebrew GCC 16.2.0) 16.2.0
    compiler from  : cxx= argument
  ---- third-party dependencies (vcpkg) ----
    command        : .vcpkg/vcpkg install --triplet=arm64-osx-gcc16 ...
    log            : build/vcpkg-install.log
    [deps] Installing 1/17 zlib:arm64-osx-gcc16@1.4...
    [deps]     Configuring arm64-osx-gcc16-dbg
    [deps]     Building arm64-osx-gcc16-dbg
    [deps] Elapsed time to handle zlib:arm64-osx-gcc16: 4.1 s
    result         : ok, packages installed (268.3s)
  ---- build ----
    modules        : video=off
    triplet        : arm64-osx-gcc16
    dependencies   : vcpkg_installed-gcc16/arm64-osx-gcc16
    output dir     : build/debug-gcc16
    flags          : -std=c++20 -Wall -Wextra -Wpedantic -g -O0
    defines        : (none)
  ```

  SCons 脚本自身输出的内容全部为英文（ASCII），在字符编码不确定的终端和 CI 日志中也不会出现乱码。
  出错时会给出用于定位的信息：依赖安装失败时，输出出错的包、出错的步骤、vcpkg 输出的最后 60 行以及日志位置；
  本项目的代码编译失败时，在结束前再次列出失败的文件和完整的命令行。

- **SCons 不会改写所指定的编译器**：指定名称则使用名称，指定路径则使用路径，传给编译命令和写入工具链文件的是同一个字符串。
  指定的是名称时，上述输出会另行注明它在当前 `PATH` 下所指向的位置。
- **未指定编译器时**，使用 SCons 找到的系统默认编译器，并在输出中提示建议显式指定。

指定编译器后，**第三方依赖也会使用该编译器重新编译**（全部重新编译约需 5–15 分钟，终端上显示当前安装到第几个包，完整输出位于 `build/vcpkg-install.log`）。
这一步是必需的：不同编译器的 C++ 标准库互不兼容（Apple clang 使用 libc++，GCC 使用 libstdc++），
由一个编译器编译的 Drogon 无法与另一个编译器编译的代码链接。

每个编译器的文件存放在各自的目录中，切换编译器时互不覆盖：

| | 不指定 | GCC 16 | clang 17 |
|---|---|---|---|
| 第三方依赖 | `vcpkg_installed/` | `vcpkg_installed-gcc16/` | `vcpkg_installed-clang17/` |
| 编译产物 | `build/debug/` | `build/debug-gcc16/` | `build/debug-clang17/` |
| vcpkg triplet | `arm64-osx` | `arm64-osx-gcc16` | `arm64-osx-clang17` |

目录名中的 `gcc16` 由编译器的类型和主版本号组成。triplet 和工具链文件自动生成于 `build/vcpkg-triplets/`。

注意事项：

- **同一个编译器应始终采用同一种写法。** `cxx=g++-16` 和 `cxx=/opt/homebrew/bin/g++-16` 共用 `gcc16` 这一组目录，
  但写入工具链文件的字符串不同，vcpkg 会将二者视为两种配置，每更换一次写法，依赖就会重新编译一次。这也是建议统一使用完整路径的原因之一。
- **`./start.sh` 使用的是未指定编译器的那一组目录**（`build/debug/`）。

更换机器或平台时同样如此：`scons` 会依据当前平台和所指定的编译器重新准备依赖。

## 接口

| 方法 | 路径 | 说明 |
|---|---|---|
| GET | `/api/health` | 服务和数据库状态 |
| POST | `/api/auth/register` | 注册，请求体 `{"email", "password", "nickname"?}`，返回 `{"token", "user"}` |
| POST | `/api/auth/login` | 登录，请求体 `{"email", "password"}`，返回 `{"token", "user"}` |
| GET | `/api/auth/me` | 当前用户 🔒 |
| GET | `/api/auth/me/stats` | 当前用户的统计 🔒：`visited_sites`、`posts`、`created_sites` |
| GET | `/api/sites?bbox=west,south,east,north` | 视野范围内的潜点（GeoJSON）；`west > east` 表示跨越 180° 经线。登录后每个潜点附带当前用户的 `visited` |
| GET | `/api/sites/clusters?bbox=...&zoom=7` | 同上，但由后端按缩放级别进行网格聚合：带有 `point_count` 的要素为聚合圈（含 `post_count` 总数和成员包围盒），其余为单个潜点。`zoom` 为 0–24 的整数，12 及以上不聚合。附加 `&mine=1` 时仅统计当前用户到访过的潜点（需登录） |
| POST | `/api/sites` | 新建潜点 🔒，请求体 `{"name", "lon", "lat", "country"?}` |
| DELETE | `/api/sites/{id}` | 删除潜点 🔒。仅创建者可以删除，且该潜点不得有其他用户的到访标记或游记；否则返回 403 或 409。每个潜点的 `deletable` 属性表示当前用户是否可以删除它 |
| PUT | `/api/sites/{id}/visit` | 标记"去过" 🔒 |
| DELETE | `/api/sites/{id}/visit` | 取消"去过" 🔒 |
| GET | `/api/sites/{id}/posts` | 潜点的游记，按时间倒序。公开游记所有人可见，私密游记仅作者可见 |
| GET | `/api/discover?exclude=3,17` | "发现"：随机返回 3 个当前用户未到访且有公开游记的潜点，每个附带最新的 2 篇公开游记。匿名可用。可选参数 `exclude` 为希望避开的潜点 id（最多 60 个）；其他潜点数量不足时，这些潜点仍可能出现 |
| POST | `/api/uploads/presign` | 申请照片上传地址 🔒，请求体 `{"content_type"}`，返回 `{"key", "upload_url"}` |
| POST | `/api/posts` | 发布游记 🔒，请求体 `{"site_id", "title", "content"?, "dive_date"?, "max_depth_m"?, "visibility"?, "photos"?: [{"key", "width"?, "height"?}]}` |
| DELETE | `/api/posts/{id}` | 删除本人的游记 🔒 |

照片上传分为两步：首先调用 `/api/uploads/presign` 取得 `upload_url`，然后由浏览器将文件直接 `PUT` 到该地址（10 分钟内有效），最后在发布游记时附上 `key`。游记中的照片以限时下载地址（1 小时内有效）的形式返回。

🔒 表示需要请求头 `Authorization: Bearer <token>`。错误统一以 `{"error": "..."}` 的形式返回。

## 视频模块（可选）

视频模块支持上传视频，并在后台使用 ffmpeg 生成封面、数秒的预览以及转码后的播放版本。代码全部位于 `src/videos/`，
**默认不参与编译**，需通过编译开关启用：

```bash
brew install ffmpeg
scons video=1                   # 编译进主程序；不带 video=1 重新编译即可去除
scons video=1 test              # 同时运行视频模块的单元测试
```

也可以使用 `./start.sh --video`。切换该开关会使后端全部重新编译（约半分钟）。

- **开关关闭时**：`src/videos/` 和 `tests/video_*.cpp` 完全不参与编译，下列接口均返回 404。
- **表结构不受开关影响**：`videos` 表由迁移 `20261208000000_videos.sql` 创建，始终存在；
  开关仅决定程序中是否包含这部分功能，启用或关闭均无需修改表结构。
- **查询开关状态**：`GET /api/health` 返回的 `features.video` 表示模块是否启用，启动日志中也有相应的记录。
- **启动时检查 ffmpeg**：开关已启用但找不到 `ffmpeg` 或 `ffprobe` 时，后端拒绝启动并说明原因。
  可通过环境变量 `FFMPEG_PATH` 和 `FFPROBE_PATH` 指定二者的位置。

| 方法 | 路径 | 说明 |
|---|---|---|
| POST | `/api/videos/presign` | 申请上传地址 🔒，请求体 `{"content_type"}`（`video/mp4`、`video/quicktime`、`video/webm`），返回 `{"key", "upload_url", "max_bytes", "max_duration_seconds"}` |
| POST | `/api/videos` | 将已上传的文件登记到本人的游记 🔒，请求体 `{"post_id", "key"}`，返回状态为 `pending` 的视频 |
| GET | `/api/videos/{id}` | 查询单个视频，前端以此轮询处理进度。可见性与所属游记一致 |
| GET | `/api/sites/{id}/videos` | 某个潜点下所有可见游记的视频，返回 `{"videos": [...]}`，通过 `post_id` 与游记对应 |
| DELETE | `/api/videos/{id}` | 删除本人的视频 🔒 |

视频对象的字段：`id`、`post_id`、`status`（`pending` → `processing` → `ready` 或 `failed`）、`duration_ms`、
`width`、`height`、`poster_url`、`preview_url`、`playback_url`（这三个地址仅在 `ready` 时有值，1 小时内有效）、
`error`（仅在 `failed` 时有值）。

处理流程：浏览器将文件直接 `PUT` 到 `upload_url` → 调用 `POST /api/videos` 登记 → 后台线程从 `videos` 表中
领取任务，依次执行 `ffprobe`（检查格式、时长和大小）和三次 `ffmpeg`（封面、播放版本、预览），并将结果上传回对象存储。
`videos` 表本身即任务队列，因此服务重启后未完成的任务会继续处理；每个视频最多尝试 3 次。

限制（`src/videos/video.h` 中的常量）：每篇游记 1 个视频，最长 5 分钟，最大 500 MB。
播放版本为 H.264 + AAC 的 MP4，长边不超过 1280 像素，并去除了原始文件中的元数据（手机拍摄的视频带有拍摄地点）。

前端在启动时读取 `features.video`，仅在后端支持时加载视频相关的界面（见 `frontend/README.md`）。

尚未实现的部分：原始文件以及已删除视频的产物不会从对象存储中清理（照片同样如此）。

## 配置

配置通过环境变量提供，默认值与 `docker-compose.yml` 一致：

| 变量 | 默认值 |
|---|---|
| `LISTEN_HOST` / `PORT` | `0.0.0.0` / `8080` |
| `DB_HOST` / `DB_PORT` | `127.0.0.1` / `5432` |
| `DB_NAME` / `DB_USER` / `DB_PASSWORD` | `divingmap` |
| `S3_ENDPOINT` | `http://localhost:9000`（该地址也须能被浏览器访问） |
| `S3_REGION` / `S3_BUCKET` | `us-east-1` / `divingmap` |
| `S3_ACCESS_KEY` / `S3_SECRET_KEY` | 与 `docker-compose.yml` 中的 storage 服务一致 |
| `JWT_SECRET` | 未设置时每次启动随机生成（重启后需重新登录）；设置时至少 32 个字符 |

## 目录

- `SConstruct`：构建脚本，同时负责调用 vcpkg 安装依赖
- `vcpkg.json`：依赖清单
- `scripts/bootstrap.sh`：准备 vcpkg 本身，`scons` 在需要时自动调用
- `src/`：源码，`main.cpp` 之外的部分编译为静态库 `divingmap_core`，供测试复用
- `src/videos/`：可选的视频模块，仅在 `scons video=1` 时编译；`src/feature_flags.h` 中定义了各编译开关对应的常量
- `tests/`：Catch2 单元测试
- `db/`：数据库。表结构、索引、迁移和示例数据的说明见 [db/README.md](db/README.md)
- `db/migrations/`：dbmate 迁移（纯 SQL）。新增迁移时手动创建 `YYYYMMDDHHMMSS_名称.sql`，其中包含 `-- migrate:up` 和 `-- migrate:down` 两段

## 编码规范

提交前可在仓库根目录运行 `ci/static_check.sh backend`，使用 clang-tidy 进行静态检查（规则见 `.clang-tidy`）；
每次推送后 CI 也会执行相同的检查，见根目录 README 的"静态代码检查"一节。

代码风格参照 [C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)：

| 规则 | 做法 |
| --- | --- |
| NL.10 | 所有名称均采用小写加下划线的 `snake_case`，与标准库和 Linux 的惯例一致：函数、变量、常量、枚举值，以及自定义的类型、concept 和类型别名（`bounding_box`、`token_service`、`cluster_point`）。仅模板参数使用单个大写字母（`F`、`T`、`R`） |
| 命名冲突 | 类型与变量容易重名时，为类型选用更具体的名称（`dive_site`、`trip_post`、`app_config`），类型别名加 `_type` 后缀（`clock_type`），全局访问函数加 `get_` 前缀（`get_token_service()`） |
| 私有成员 | 类的私有成员函数以下划线开头（`_presign()`、`_run()`），私有数据成员以下划线结尾（`config_`）。前者由 clang-tidy 检查 |
| NL.9 / Enum.5 | 全大写名称仅用于宏（即头文件保护），常量和枚举值均不使用 |
| SF.8 | 头文件使用 `#ifndef DIVINGMAP_<路径>_H` 保护，不使用 `#pragma once` |
| SF.10 | 直接包含所用到的头文件，不依赖其他头文件的间接包含 |
| SF.22 | 仅在单个 `.cpp` 中使用的实体放入匿名命名空间 |
| Enum.3 | 枚举一律使用 `enum class` |
| ES.45 | 不使用魔法数字，应为其定义具名常量 |
| F.19 | `T&&` 形式的参数仅用于转发；只读的可调用对象按 `const F&` 传递 |
| CP.53 | 协程的参数按值传递，不传引用 |
