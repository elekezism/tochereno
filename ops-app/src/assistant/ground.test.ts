import { expect, test } from 'vitest';
import { groundActions } from './plan';

const one = (message: string, action: Record<string, unknown>) => groundActions(message, [{ type: 'x', ...action }])[0]!;

test('a customer name the model changed is taken back from the message', () => {
  expect(one('create new "Concrete Foundation" for customer "Co Nhi", the cost is 5400', { name: 'Concrete Foundation', client: 'Cinh', value: 5400 }))
    .toMatchObject({ name: 'Concrete Foundation', client: 'Co Nhi', value: 5400 });
  expect(one('new project Concrete Foundation for customer Co Nhi, cost 5400', { name: 'Concrete Foundation', client: 'Cinh' }).client).toBe('Co Nhi');
  expect(one('tạo công trình sơn nhà cho chị Lan giá 3200', { name: 'sơn nhà', client: 'Chilan' }).client).toBe('chị Lan');
});

test('names that are in the message are left alone', () => {
  expect(one('spent 250 at lowes for belindas gate', { project: 'Belinda’s gate' }).project).toBe('Belinda’s gate');
  expect(one('ứng a Minh 500', { worker: 'Minh' }).worker).toBe('Minh');
  expect(one('Vy Auburn materials 941', { project: 'Vy Auburn' }).project).toBe('Vy Auburn');
});

test('a name inside a longer word is left to the app’s own fuzzy matching', () => {
  expect(one('Minhh worked full day today', { worker: 'Minh' }).worker).toBe('Minh');
});

test('nothing similar in the message: the model’s value is kept', () => {
  expect(one('how is business', { topic: 'projects', project: 'everything' }).project).toBe('everything');
});
