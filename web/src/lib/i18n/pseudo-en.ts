// The catalog of the build mode `pseudo` (T1): scripts/pseudo.ts gives it to index.ts in place
// of ./en. The normal build never imports this file.
import { en as source } from './en';
import { pseudoCatalog } from './pseudo';

export const en = pseudoCatalog(source);
