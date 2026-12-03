// Before packaging: copies the repository's LICENSE into the extension,
// which vsce puts in the .vsix.

import { copyFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
copyFileSync(join(here, '..', '..', '..', 'LICENSE'), join(here, '..', 'LICENSE'));
