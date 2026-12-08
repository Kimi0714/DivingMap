# DivingMap 数据库

数据库为 PostgreSQL 17 + PostGIS 3.5，本地环境由仓库根目录的 `docker-compose.yml` 启动（服务名 `db`，库名、用户名和密码均为 `divingmap`，端口 5432）。

本目录包含以下内容：

| 路径 | 内容 |
|---|---|
| `migrations/` | 表结构的迁移，使用 [dbmate](https://github.com/amacneil/dbmate) 执行，纯 SQL |
| `seed.sql` | 51 个真实潜点及其英文简介 |
| `seed_demo.sql` | 300 个随机位置的虚构潜点，仅用于观察地图聚合的效果，通常不导入 |

照片和视频的文件本身不存放在数据库中，而是存放在对象存储（SeaweedFS，S3 接口）中；数据库仅保存其对象键。

## 表之间的关系

```mermaid
erDiagram
    users ||--o{ dive_sites : "created_by（创建）"
    users ||--o{ visits : "去过"
    dive_sites ||--o{ visits : ""
    users ||--o{ posts : "写"
    dive_sites ||--o{ posts : "属于"
    posts ||--o{ photos : "带"
    posts ||--o{ videos : "带"
```

共有 6 张表：`users`（用户）、`dive_sites`（潜点）、`visits`（"去过"标记）、`posts`（游记）、`photos`（游记的照片）、`videos`（游记的视频）。
此外还有 dbmate 自身使用的 `schema_migrations`（记录已执行的迁移）和 PostGIS 自带的 `spatial_ref_sys`。

所有主键均为 `bigint generated always as identity`：由数据库自增生成，插入时不能自行指定。

## 表结构

### users — 用户

| 列 | 类型 | 说明 |
|---|---|---|
| `id` | bigint，主键 | |
| `email` | text，唯一 | 用于登录。后端在写入前已将其转为小写并去除首尾空白 |
| `password_hash` | text | scrypt 的计算结果，格式为 `scrypt$N$r$p$盐$哈希`；参数记录在字符串中，日后调整参数不影响已有密码 |
| `nickname` | text | 用于显示的名称 |
| `created_at` | timestamptz | 默认 `now()` |

`seed.sql` 会创建一个资料账号 `guide@divingmap.invalid`（昵称 Dive Site Guide），其 `password_hash` 为 `!`，不是合法的哈希值，因此无法登录。

### dive_sites — 潜点

| 列 | 类型 | 说明 |
|---|---|---|
| `id` | bigint，主键 | |
| `name` | text | 名称，不要求唯一 |
| `location` | geography(Point, 4326) | 位置。写入时使用 `ST_SetSRID(ST_MakePoint(经度, 纬度), 4326)::geography`，注意经度在前 |
| `country` | text，可空 | 两位国家代码，如 `NZ` |
| `created_by` | bigint，可空 → `users.id` | 创建者。用户被删除时置为 NULL，潜点保留 |
| `created_at` | timestamptz | 默认 `now()` |

"是否可以删除"不是表中的一列，而是在查询时计算得出：创建者为当前用户，且不存在其他用户的 `visits` 和 `posts`。

### visits — "去过"标记

| 列 | 类型 | 说明 |
|---|---|---|
| `user_id` | bigint → `users.id` | 与 `site_id` 共同构成主键：一个用户对一个潜点至多有一条记录 |
| `site_id` | bigint → `dive_sites.id` | |
| `visited_at` | date，可空 | 到访日期。发布游记时自动标记，取游记中的潜水日期 |
| `created_at` | timestamptz | 默认 `now()` |

发布游记时会自动插入一条记录（已存在则不作改动）；删除游记不会撤销该记录。

### posts — 游记

| 列 | 类型 | 说明 |
|---|---|---|
| `id` | bigint，主键 | |
| `site_id` | bigint → `dive_sites.id` | 游记所属的潜点 |
| `user_id` | bigint → `users.id` | 作者 |
| `title` | text | 后端限制最多 100 个字符 |
| `content` | text | 默认为空字符串；后端限制最多 20 000 字节 |
| `dive_date` | date，可空 | 潜水日期 |
| `max_depth_m` | numeric(5, 1)，可空 | 最大深度（米），约束 `>= 0`；后端另行限制不超过 350 |
| `visibility` | text | `public` 或 `private`（有 check 约束），默认 `public`。私密游记仅作者可见 |
| `created_at` | timestamptz | 默认 `now()` |

潜点的"游记数"同样在查询时计算得出，仅统计公开游记。

### photos — 游记的照片

| 列 | 类型 | 说明 |
|---|---|---|
| `id` | bigint，主键 | |
| `post_id` | bigint → `posts.id` | |
| `object_key` | text | 对象存储中的键：`photos/<用户 id>/<32 位十六进制>.<jpg\|png\|webp>` |
| `width` / `height` | integer，可空 | 像素尺寸，前端据此在图片加载完成前预留位置 |
| `sort_order` | integer | 在游记中的顺序，默认 0 |

### videos — 游记的视频

该表始终存在，但仅当后端编译时启用了视频模块（`scons video=1`）才会被读写；未启用时该表为空，且不被访问。
因此，启用或关闭该开关均无需修改表结构。

| 列 | 类型 | 说明 |
|---|---|---|
| `id` | bigint，主键 | |
| `post_id` | bigint → `posts.id` | 后端限制每篇游记 1 个视频 |
| `source_key` | text，唯一 | 用户上传的原始文件：`videos/<用户 id>/<32 位十六进制>.<mp4\|mov\|webm>` |
| `status` | text | `pending` → `processing` → `ready` 或 `failed`（有 check 约束），默认 `pending` |
| `duration_ms` | integer，可空 | 时长（毫秒），处理完成后填写 |
| `width` / `height` | integer，可空 | 画面的显示尺寸（竖向拍摄的视频已作换算），处理完成后填写 |
| `poster_key` | text，可空 | 封面：`videos/<用户 id>/<同一名称>/poster.jpg` |
| `preview_key` | text，可空 | 5 秒的预览：`…/preview.mp4` |
| `playback_key` | text，可空 | 转码后的播放版本：`…/playback.mp4` |
| `error` | text，可空 | 失败原因，面向用户展示 |
| `attempts` | integer | 已尝试处理的次数，默认 0；尝试 3 次后仍失败则不再重试 |
| `sort_order` | integer | 在游记中的顺序，默认 0 |
| `created_at` | timestamptz | 默认 `now()` |
| `updated_at` | timestamptz | 状态最近一次变化的时间。处于"处理中"且超过 45 分钟没有变化的记录会被重新领取 |

该表同时充当视频处理的任务队列：后台线程使用 `for update skip locked` 领取状态为 `pending` 的行，无需另设消息队列。

## 级联删除

所有外键均设置了 `on delete`，删除一行时由数据库自行处理下游数据：

| 删除 | 连带删除 | 不受影响 |
|---|---|---|
| 用户 | 该用户的游记（及其中的照片、视频）和"去过"标记 | 该用户创建的潜点（`created_by` 置为 NULL） |
| 潜点 | 该潜点下所有用户的游记（及照片、视频）和"去过"标记 | |
| 游记 | 该游记的照片和视频 | "去过"标记 |

数据库仅删除行。对象存储中对应的文件**不会**随之删除，目前尚无清理这些文件的机制。

## 索引

主键和唯一约束自带索引（`users.email`、`videos.source_key`、`visits (user_id, site_id)` 等），此外还建立了以下索引：

| 索引 | 用途 |
|---|---|
| `dive_sites_location_idx`：gist (`location`) | geography 类型上的运算（例如按距离查找附近的潜点）。目前尚无查询使用该索引，为后续功能预留 |
| `dive_sites_location_geom_idx`：gist (`location::geometry`) | 地图按视野矩形查询潜点。查询条件为 `location::geometry && ST_MakeEnvelope(…)`，上一行的 geography 索引对该表达式不生效，因此单独建立了表达式索引 |
| `posts_site_id_idx`、`posts_user_id_idx` | 查询某个潜点的游记、某个用户的游记 |
| `photos_post_id_idx`、`videos_post_id_idx` | 查询某篇游记的照片、视频 |
| `videos_queue_idx`：(`id`) where `status in ('pending', 'processing')` | 后台任务查找尚未处理完成的视频。该索引为部分索引，仅包含未处理完成的行，其大小不随表的增长而增长 |

## 迁移

| 文件 | 内容 |
|---|---|
| `20261207000000_init.sql` | 启用 PostGIS；创建 `users`、`dive_sites`、`visits`、`posts`、`photos` |
| `20261207010000_dive_sites_geom_index.sql` | `dive_sites_location_geom_idx` |
| `20261208000000_videos.sql` | `videos` 表及其两个索引 |

在仓库根目录执行：

```bash
docker compose run --rm --build migrate up        # 执行尚未执行的迁移
docker compose run --rm --build migrate status    # 查看各迁移的执行状态
docker compose run --rm --build migrate rollback  # 回滚最近一次迁移
```

`./start.sh` 每次启动时都会执行第一条命令。

新增迁移时，在 `migrations/` 下手动创建 `YYYYMMDDHHMMSS_名称.sql`，并写入以下两段：

```sql
-- migrate:up
create table …;

-- migrate:down
drop table …;
```

约定如下：

- **已执行的迁移不得修改**，需要调整结构时应新增迁移。dbmate 仅依据文件名中的时间戳判断迁移是否已执行，内容修改后不会重新执行。
- **`--build` 不可省略**：迁移文件被打包进镜像（不依赖 Docker 的目录共享），不重新构建时，新增的文件不在镜像中。
- **`migrate:down` 必须能够完整撤销 `up` 所做的改动**，回滚依赖于此。

## 示例数据

```bash
docker compose exec -T db psql -U divingmap -d divingmap < backend/db/seed.sql
python3 backend/scripts/seed_photos.py
```

第一条命令导入 51 个真实潜点，每个潜点附带一篇归属于资料账号的英文简介；第二条命令为其中 40 个潜点添加来自维基共享资源的照片（需要联网）。
两条命令均可重复执行，已存在的数据会被跳过。`./start.sh` 默认执行这两步，使用 `--no-seed` 可跳过。

## 常用命令

```bash
docker compose exec db psql -U divingmap -d divingmap                 # 进入交互式 psql
docker compose exec -T db psql -U divingmap -d divingmap -c '\dt'     # 列出所有表
docker compose exec -T db psql -U divingmap -d divingmap -c '\d videos'   # 查看某张表的结构
```

清空全部数据并重新开始（**将删除所有数据，包括对象存储中的照片和视频**）：

```bash
docker compose down -v
```

此后再次运行 `./start.sh`，脚本会重新建表并导入示例数据。
