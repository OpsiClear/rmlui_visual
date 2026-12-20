const { realpathSync } = require('node:fs');
const assert = require('node:assert/strict');

// The source tree may still exist on the SDK builder's machine.
assert.equal(realpathSync(process.argv[1]), realpathSync(process.env.EXPECTED_ENTRY));
