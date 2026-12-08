# DivingMap 前端

前端基于 React、TypeScript 和 Vite，地图使用 MapLibre GL JS，底图来自 OpenFreeMap。

```bash
npm install
npm run dev         # http://localhost:5173，/api 请求代理到 localhost:8080 的后端
npm run build
npm run typecheck   # 类型检查（TypeScript 7）
npm run lint        # ESLint，规则见 eslint.config.js
```

依赖中包含两个 TypeScript：

- `typescript`（6.x）仅供 ESLint 解析代码使用，原因是 typescript-eslint 尚不支持 7.x。
- `typescript-native`（7.x）是实际用于类型检查的编译器。

因此，类型检查应使用 `npm run typecheck`，不应直接执行 `npx tsc`。

后端不在 `localhost:8080` 时，通过环境变量指定其地址：`BACKEND_URL=http://localhost:8091 npm run dev`。

## 可选功能

页面启动时会请求一次 `/api/health`，根据返回的 `features` 得知后端编译了哪些可选功能
（见 `src/features.tsx`，组件中通过 `useFeatures()` 读取）。请求失败或后端为旧版本时，按不支持任何可选功能处理。

目前的可选功能只有视频（后端以 `scons video=1` 编译）。其代码全部位于 `src/video/`，单独打包并按需加载：

- 后端不支持时，界面上不出现任何与视频相关的内容，浏览器不会下载这部分代码，也不会请求视频接口。
- 后端支持时，游记表单中增加"＋ 视频"按钮；游记中的视频显示封面，鼠标悬停时播放预览，点击后播放完整视频。
  刚上传的视频显示"处理中"，前端每两秒向后端查询一次，处理完成后自动替换为封面。

`src/video/` 之外的文件只能通过 `import type` 引用其中的类型；需要使用其中的函数或组件时，应使用 `lazy()` 或动态 `import()`，
否则这部分代码将被打入主包。
