/**
 * @file sitePreview.ts
 * @brief Builds the DOM content of the popup shown while the mouse hovers over a dive site.
 *
 * The content is built with plain DOM calls rather than React because it is handed to a MapLibre Popup
 * through setDOMContent.
 */

import type { Post, SiteProperties } from "./api";

/**
 * @brief Maximum number of posts listed in the hover preview.
 */
const MAX_POSTS = 3;
/**
 * @brief Maximum number of characters of each post's content shown in the preview.
 */
const SNIPPET_LENGTH = 60;

/**
 * @brief What the preview shows below the site name: a loading note, the loaded posts, or a load error.
 */
export type PreviewState =
  | { status: "loading" }
  | { status: "loaded"; posts: Post[] }
  | { status: "error" };

/**
 * @brief Creates an element with a class name and, optionally, text content.
 *
 * @param tag Tag name.
 * @param className Value for the element's `class`.
 * @param text Text content; nothing is set when omitted.
 * @returns The new, detached element.
 */
function element(
  tag: string,
  className: string,
  text?: string,
): HTMLElement {
  const node = document.createElement(tag);
  node.className = className;
  if (text !== undefined) {
    // Always use textContent: site names, post titles and post content are user input and must not be parsed
    // as HTML.
    node.textContent = text;
  }
  return node;
}

/**
 * @brief Shortens post content for the preview.
 *
 * @param content Full content of a post.
 * @returns The content with every run of whitespace collapsed to one space and trimmed; when longer than
 * SNIPPET_LENGTH it is cut there and an ellipsis is appended.
 */
function snippet(content: string): string {
  const flat = content.replace(/\s+/g, " ").trim();
  // Cut by code point so that an emoji is not split in half.
  const chars = Array.from(flat);
  return chars.length > SNIPPET_LENGTH
    ? `${chars.slice(0, SNIPPET_LENGTH).join("")}…`
    : flat;
}

/**
 * @brief Builds the row for one post.
 *
 * @param post The post.
 * @returns A row with the title, a meta line (author, dive date and maximum depth, where present), a content
 * snippet when the post has content, and the first photo when the post has photos.
 */
function postRow(post: Post): HTMLElement {
  const row = element("div", "preview-post");

  const text = element("div", "preview-post-text");
  text.append(element("div", "preview-post-title", post.title));

  const meta = [
    post.author.nickname,
    post.dive_date,
    post.max_depth_m !== null ? `最深 ${post.max_depth_m} 米` : null,
  ].filter(Boolean);
  text.append(element("div", "preview-post-meta", meta.join(" · ")));

  if (post.content) {
    text.append(element("div", "preview-post-snippet", snippet(post.content)));
  }
  row.append(text);

  const cover = post.photos[0];
  if (cover) {
    const image = document.createElement("img");
    image.className = "preview-post-photo";
    image.src = cover.url;
    image.alt = "";
    row.append(image);
  }
  return row;
}

/**
 * @brief Builds the preview content shown while the mouse hovers over a dive site.
 *
 * @param site The hovered site; its name is the preview title.
 * @param state Loading state of the site's posts.
 * @returns A detached element: the title followed by a status note (loading, error, or no posts), or by up to
 * MAX_POSTS post rows and a closing hint that also says how many more posts there are.
 */
export function renderSitePreview(
  site: SiteProperties,
  state: PreviewState,
): HTMLElement {
  const root = element("div", "preview");
  root.append(element("div", "preview-title", site.name));

  if (state.status === "loading") {
    root.append(element("div", "preview-note", "加载中…"));
    return root;
  }
  if (state.status === "error") {
    root.append(element("div", "preview-note", "游记加载失败"));
    return root;
  }
  if (state.posts.length === 0) {
    root.append(element("div", "preview-note", "还没有游记"));
    return root;
  }

  for (const post of state.posts.slice(0, MAX_POSTS)) {
    root.append(postRow(post));
  }
  const hidden = state.posts.length - MAX_POSTS;
  root.append(
    element(
      "div",
      "preview-note",
      hidden > 0 ? `还有 ${hidden} 篇，点击潜点查看全部` : "点击潜点查看详情",
    ),
  );
  return root;
}
