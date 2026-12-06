// `npm run preview:mocks`: the preview of the built page with the mocks (scripts/preview-mocks.ts).
import { mergeConfig, type ConfigEnv, type UserConfig } from 'vite';
import base from './vite.config.ts';
import { previewMocksPlugin } from './scripts/preview-mocks.ts';

export default (env: ConfigEnv): UserConfig =>
	mergeConfig(base(env), { plugins: [previewMocksPlugin()] });
