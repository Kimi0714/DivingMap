/**
 * @file eslint.config.js
 * @brief ESLint configuration of the frontend (flat config).
 *
 * Type-aware linting is switched on: the rules read the types from tsconfig.json, which lets them find
 * problems the compiler accepts, such as a promise nobody awaits.
 *
 * @note ESLint parses the sources with the `typescript` package (6.x, the last line with the JavaScript
 *       API that typescript-eslint needs). The type check itself (`npm run typecheck`) uses TypeScript 7,
 *       installed under the alias `typescript-native`.
 */
import js from "@eslint/js";
import reactHooks from "eslint-plugin-react-hooks";
import globals from "globals";
import tseslint from "typescript-eslint";

export default tseslint.config(
  { ignores: ["dist", "node_modules"] },
  {
    files: ["**/*.{ts,tsx}"],
    extends: [
      js.configs.recommended,
      tseslint.configs.recommendedTypeChecked,
      tseslint.configs.stylisticTypeChecked,
      reactHooks.configs.flat.recommended,
    ],
    rules: {
      // The code base declares object shapes with `type` throughout; either form is fine.
      "@typescript-eslint/consistent-type-definitions": "off",
      // React ignores what an event handler returns, so passing an async function as a handler is safe.
      // Promises dropped anywhere else are still reported by no-floating-promises.
      "@typescript-eslint/no-misused-promises": ["error", { checksVoidReturn: { attributes: false } }],
      // Several effects reset their state ("loading" again, empty list) right before they start a request,
      // so that stale data of the previous site or user is never shown. The extra render this costs is
      // accepted; restructuring every such effect is not worth it here.
      "react-hooks/set-state-in-effect": "off",
    },
    languageOptions: {
      ecmaVersion: 2022,
      globals: globals.browser,
      parserOptions: {
        projectService: true,
        tsconfigRootDir: import.meta.dirname,
      },
    },
  },
  {
    // The configuration files run in Node.js, not in the browser.
    files: ["eslint.config.js", "vite.config.ts"],
    languageOptions: { globals: globals.node },
  },
  {
    files: ["eslint.config.js"],
    extends: [js.configs.recommended],
  },
);
