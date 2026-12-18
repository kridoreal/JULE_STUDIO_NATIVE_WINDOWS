'use strict';

const fs = require('node:fs');
const path = require('node:path');

const lockPath = path.resolve('package-lock.json');
const outputPath = path.resolve(process.argv[2] || '');
const stagedRoot = path.dirname(outputPath);
const fallbackLicenses = new Map([
  [
    '@bufbuild/protobuf@2.17.0',
    [
      'licenses/npm/@bufbuild/protobuf@2.17.0/LICENSE-APACHE-2.0.txt',
      'licenses/npm/@bufbuild/protobuf@2.17.0/LICENSE-BSD-3-Clause.txt',
    ],
  ],
  ['agent-base@6.0.2', ['licenses/npm/agent-base@6.0.2/LICENSE.txt']],
  [
    'https-proxy-agent@5.0.1',
    ['licenses/npm/https-proxy-agent@5.0.1/LICENSE.txt'],
  ],
]);
const requiredFiles = [
  'licenses/Node-LICENSE.txt',
  'licenses/qt/Qt-LGPL-3.0-only.txt',
  'licenses/qt/qtbase-6.8.3.spdx.json',
  'licenses/qt/qtmultimedia-6.8.3.spdx.json',
];

function assertFile(relativePath) {
  const absolutePath = path.join(stagedRoot, relativePath);
  if (!fs.existsSync(absolutePath) || !fs.statSync(absolutePath).isFile()) {
    throw new Error(`Required third-party license file is missing: ${relativePath}`);
  }
}

function packageLicenseFiles(packageDirectory) {
  return fs
    .readdirSync(packageDirectory)
    .filter((name) => /^(license|licence|copying|notice)(?:$|[._-])/i.test(name))
    .sort();
}

if (process.argv.length !== 3 || !fs.existsSync(lockPath)) {
  throw new Error('Usage: node scripts/generate-third-party-notices.js <output-file>');
}

for (const requiredFile of requiredFiles) {
  assertFile(requiredFile);
}

const lock = JSON.parse(fs.readFileSync(lockPath, 'utf8'));
const packageEntries = Object.entries(lock.packages)
  .filter(([name]) => name.startsWith('node_modules/'))
  .sort(([left], [right]) => left.localeCompare(right));
const packageNotices = [];

for (const [lockName, metadata] of packageEntries) {
  const packageName = lockName.slice('node_modules/'.length);
  const identifier = `${packageName}@${metadata.version}`;
  if (!metadata.license) {
    throw new Error(`License metadata is missing for ${identifier}`);
  }

  const packageDirectory = path.join(stagedRoot, 'node_modules', packageName);
  if (!fs.existsSync(packageDirectory)) {
    throw new Error(`Runtime package is missing from the staged payload: ${identifier}`);
  }

  const packageFiles = packageLicenseFiles(packageDirectory);
  let licensePaths = packageFiles.map((name) =>
    path.posix.join('node_modules', packageName.replaceAll(path.sep, '/'), name),
  );
  if (licensePaths.length === 0) {
    licensePaths = fallbackLicenses.get(identifier) || [];
  }
  if (licensePaths.length === 0) {
    throw new Error(`No license text is staged for ${identifier} (${metadata.license})`);
  }
  for (const licensePath of licensePaths) {
    assertFile(licensePath);
  }

  packageNotices.push(
    `- ${identifier} - ${metadata.license} - ${licensePaths.join(', ')}`,
  );
}

const nodeVersion = process.version;
const notice = [
  'JULE STUDIO Native Windows - Third-Party Notices',
  '',
  'This inventory is generated from package-lock.json and the runtime payload.',
  'The listed license texts are included at the paths shown below.',
  '',
  '## Qt',
  '',
  `Qt 6.8.3 runtime modules: Qt Core, Network, Widgets, Gui and Multimedia.`,
  'The bundled Qt SPDX documents enumerate Qt and its third-party components.',
  'See licenses/qt/qtbase-6.8.3.spdx.json and',
  'licenses/qt/qtmultimedia-6.8.3.spdx.json. The Qt LGPLv3 text is at',
  'licenses/qt/Qt-LGPL-3.0-only.txt. The Qt SBOM lists alternative license',
  'options; the exact licensing basis and corresponding-source obligations',
  'must be reviewed before public distribution.',
  'Source locations and component revisions are recorded in the Qt SPDX files.',
  '',
  '## Node.js',
  '',
  `Node.js ${nodeVersion} is distributed under the license text at`,
  'licenses/Node-LICENSE.txt, including notices for bundled components.',
  '',
  '## Microsoft Visual C++ Runtime',
  '',
  'The Microsoft Visual C++ v143 runtime DLLs are included under the',
  'applicable Microsoft Visual Studio redistribution terms.',
  '',
  '## npm runtime dependencies',
  '',
  ...packageNotices,
  '',
  'AGPL-3.0-only dependencies are included: tiktok-live-connector and',
  'tiktok-live-proto. Their upstream license files remain in their package',
  'directories. This inventory does not determine whether the application',
  'and these dependencies form a combined work or satisfy source obligations.',
  'Obtain qualified legal review before distributing this package.',
  'The project license for JULE STUDIO itself has not been specified.',
  '',
].join('\n');

fs.writeFileSync(outputPath, notice, 'utf8');
console.log(`Wrote notices for ${packageEntries.length} npm runtime packages to ${outputPath}`);
