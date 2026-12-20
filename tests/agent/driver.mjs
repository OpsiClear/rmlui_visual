import assert from 'node:assert/strict';
import { createInterface } from 'node:readline';

// Reuse the provider's call ID across turns: approvals and completions must also belong to the run.
const callId = 'step-1';
let pending;

function emit(id, event, body = {}) {
    process.stdout.write(JSON.stringify({ id, event, ...body }) + '\n');
}

function call(id, name, args) {
    pending = { id, name };
    emit(id, 'tool', { callId, name, args });
}

function answer(id, ...chunks) {
    for (const text of chunks) emit(id, 'delta', { text });
    emit(id, 'done');
}

function run({ id, messages }) {
    const prompt = messages.at(-1);
    assert.equal(prompt.role, 'user');
    assert(!JSON.stringify(messages.slice(0, -1)).includes('iVBORw0KGgo'), 'image sent again with history');
    switch (prompt.text) {
        case 'Create a marker':
            return call(id, 'add_cube', { name: 'Marker' });
        case 'Process batch':
            return call(id, 'process_batch', {});
        case 'Statistics':
            return call(id, 'numeric_statistics', { values: [-7, 1, 5, 9] });
        case 'Dimensions?': {
            assert.equal(prompt.images.length, 1);
            const image = Buffer.from(prompt.images[0].split(',')[1], 'base64');
            return answer(id, String(image.readUInt32BE(16)), ' x ', String(image.readUInt32BE(20)));
        }
    }
    assert(prompt.text.includes('Double the width') && prompt.text.includes('Private sample'),
        'explicit selection missing from follow-up');
    assert.equal(messages[0].text, 'Dimensions?');
    const [width, height] = messages[1].text.split(' x ').map(Number);
    answer(id, String(width * 2), ' x ', String(height));
}

function result({ id, callId: returnedId, ok, text }) {
    assert.equal(pending.id, id);
    assert.equal(returnedId, callId);
    const { name } = pending;
    pending = undefined;
    if (!ok) {
        assert(text.length > 0, 'tool denied without reason');
        return answer(id, 'Declined: ', name);
    }
    const value = JSON.parse(text);
    if (name === 'add_cube') {
        assert(value.changed && value.created.length === 1);
        return answer(id, 'Created ', value.created[0]);
    }
    assert.equal(name, 'numeric_statistics');
    const { count, min, max, mean, stddev } = value;
    answer(id, `${count} values, span ${max - min}`, `, mean ${mean}, sd ${stddev.toFixed(2)}`);
}

for await (const line of createInterface({ input: process.stdin, crlfDelay: Infinity })) {
    const request = JSON.parse(line);
    try {
        if (request.op === 'run') {
            assert(!pending, 'overlapping runs');
            if (request.messages.at(-1).text === 'Dimensions?')
                assert(!line.includes('Private sample'), 'selection included without consent');
            run(request);
        } else if (request.op === 'result') {
            result(request);
        } else {
            assert.equal(request.op, 'cancel');
            assert.equal(request.id, pending.id);
            pending = undefined;
            emit(request.id, 'cancelled');
        }
    } catch (error) {
        emit(request.id, 'error', { text: error.message });
    }
}
