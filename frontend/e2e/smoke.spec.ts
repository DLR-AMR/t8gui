import { expect, test } from '@playwright/test';

test('session, pipeline, selection and display', async ({ page }) => {
  const errors: string[] = [];
  page.on('pageerror', (error) => errors.push(error.message));
  page.on('console', (message) => {
    if (message.type() === 'error') errors.push(message.text());
  });

  await page.goto('/?token=e2e');

  // The session dialog asks for the number of processes.
  const dialog = page.getByRole('dialog', { name: 't8code session' });
  await expect(dialog).toBeVisible();
  // More processes than cores are possible, but asked about in case of a typo.
  const cores: number = (await (await page.request.get('/api/status')).json()).result.server.cores;
  await dialog.getByRole('spinbutton', { name: 'Number of processes' }).fill(String(cores + 1));
  await dialog.getByRole('button', { name: `Start on ${cores + 1} processes` }).click();
  const typo = page.getByRole('dialog', { name: `Start t8code on ${cores + 1} processes?` });
  await expect(typo).toContainText(`${cores} cores`);
  await typo.getByRole('button', { name: 'Cancel' }).click();
  await expect(typo).toHaveCount(0);
  await expect(dialog).toBeVisible();
  await dialog.getByRole('button', { name: '2', exact: true }).click();
  await dialog.getByRole('button', { name: /Start on 2/ }).click();
  await expect(page.locator('footer.status')).toContainText('2 ranks');

  // WebGL 2 must work for everything else.
  expect(await page.evaluate(() => !!document.createElement('canvas').getContext('webgl2'))).toBe(true);

  // Example cmesh and a forest from it.
  await page.getByRole('button', { name: /Examples/ }).click();
  await page.getByRole('button', { name: 'Hybrid square', exact: true }).click();
  await page.getByRole('button', { name: 'Create cmesh' }).click();
  await expect(page.getByRole('treeitem', { name: /Hybrid square/ })).toBeVisible();
  await page.getByRole('button', { name: 'New forest from the cmesh' }).click();
  await page.locator('.modal input[type=number]').first().fill('3');
  await page.getByRole('button', { name: 'Create forest' }).click();
  await expect(page.getByRole('treeitem', { name: /Level 3/ })).toContainText('384');
  await expect(page.getByRole('dialog')).toHaveCount(0);
  await expect(page.locator('footer.status')).toContainText('384 elements');
  await expect(page.locator('.spin')).toHaveCount(0);

  // Select the element in the middle and refine it.
  await page.keyboard.press('s');
  await expect(page.locator('footer.status')).toContainText('Mode: Select');
  const viewport = (await page.locator('.viewport-area').boundingBox())!;
  await page.mouse.click(viewport.x + viewport.width * 0.47, viewport.y + viewport.height * 0.47);
  await expect(page.locator('.selection .summary')).toContainText('1 element');
  await expect(page.locator('.details')).toContainText('Face neighbors');
  await page.locator('.selection .actions').getByRole('button', { name: 'Refine' }).click();
  await expect(page.getByRole('treeitem', { name: /Adapted/ })).toContainText('387');
  await expect(page.locator('footer.status')).toContainText('387 elements');
  await expect(page.locator('.spin')).toHaveCount(0);

  // Box selection.
  await page.mouse.move(viewport.x + viewport.width * 0.4, viewport.y + viewport.height * 0.4);
  await page.mouse.down();
  await page.mouse.move(viewport.x + viewport.width * 0.6, viewport.y + viewport.height * 0.6, { steps: 5 });
  await page.mouse.up();
  await expect(page.locator('.selection .summary')).toContainText('elements');

  // Element data: a Gaussian, then a Python function with a vector per element; the forest is colored by the new
  // data, and the vectors are drawn as arrows.
  await page.getByRole('tab', { name: 'Source' }).click();
  await page.getByRole('button', { name: 'Element data…' }).click();
  const dataDialog = page.getByRole('dialog', { name: /Element data/ });
  await dataDialog.getByRole('button', { name: 'Create' }).click();
  await expect(page.locator('.legend')).toContainText('Gaussian');
  await page.getByRole('button', { name: 'Element data…' }).click();
  await dataDialog.getByRole('combobox').first().selectOption('python');
  await dataDialog.getByRole('button', { name: 'Next' }).click();
  // An example replaces code of the user's own only after asking (and sets the components it returns); the dialog
  // stays open, and Escape closes only the question.
  const example = dataDialog.getByRole('combobox', { name: 'Example' });
  const question = page.getByRole('dialog', { name: /Replace your last input/ });
  await dataDialog.locator('textarea').nth(1).fill('# mine\n');
  await example.selectOption({ label: 'Empty functions' });
  await question.press('Escape');
  await expect(question).toHaveCount(0);
  await expect(dataDialog.locator('textarea').nth(1)).toHaveValue('# mine\n');
  await example.selectOption({ label: 'Empty functions' });
  await question.getByRole('button', { name: 'Replace' }).click();
  await expect(dataDialog.locator('textarea').nth(1)).toHaveValue(/def element_callback/);
  await dataDialog.getByRole('button', { name: 'Back' }).click();
  await dataDialog.getByRole('spinbutton', { name: 'Components' }).fill('2');
  await dataDialog.getByRole('button', { name: 'Next' }).click();
  await dataDialog.locator('textarea').nth(1).fill('def element_callback(data, coords, level, element_id, eclass):\n    return level, coords[0]\n');
  await dataDialog.getByRole('button', { name: 'Create' }).click();
  await expect(dataDialog).toHaveCount(0);
  await expect(page.locator('.legend')).toContainText('Custom magnitude');
  await page.getByRole('tab', { name: 'Display' }).click();
  const curved = page.locator('label.field', { hasText: 'Curved' }).getByRole('checkbox');
  await expect(curved).toBeEnabled();
  await curved.check();
  await expect(page.getByText('The geometry is linear, so the elements stay straight.')).toBeVisible();
  await curved.uncheck();
  await page.getByLabel('Display of the active object').locator('select').first().selectOption('vectors');
  await expect(page.getByRole('spinbutton', { name: 'Length of an arrow per unit of magnitude' })).toHaveValue('1');

  // The view of one process, with its ghosts; then everything again.
  const show = page.locator('label.field', { hasText: 'Show' }).locator('select');
  await show.selectOption('1');
  await expect(page.locator('.legend')).toContainText(/Process 1: .* ghosts/);
  await show.selectOption('');
  await expect(page.locator('.legend')).not.toContainText('Process 1');

  // Display settings: clip, space-filling curve, rank coloring, dark theme.
  await page.locator('label.field', { hasText: 'SFC curve' }).locator('input').check();
  await page.getByRole('checkbox', { name: /Clip/ }).check();
  await page.getByLabel('Display of the active object').locator('select').nth(1).selectOption('mpi_rank');
  await expect(page.locator('.legend')).toContainText('Rank 1');
  await page.getByRole('button', { name: /Theme:/ }).click();
  await page.getByRole('button', { name: /Theme:/ }).click();
  await expect(page.locator('html')).toHaveAttribute('data-theme', 'dark');

  // Saving the state downloads the pipeline.
  const download = page.waitForEvent('download');
  await page.getByRole('button', { name: 'Save the pipeline and display settings' }).click();
  const file = await download;
  expect(file.suggestedFilename()).toMatch(/t8gui-state/);

  await page.screenshot({ path: 'test-results/smoke.png' });

  // A crashing rank opens a popup with what t8code printed; restarting replays the pipeline.
  const status = await (await page.request.get('/api/status')).json();
  process.kill(status.result.session.pids.at(-1), 'SIGSEGV');
  const crash = page.getByRole('dialog', { name: 't8code crashed' });
  await expect(crash.locator('.output')).toContainText('Caught signal SEGV');
  await expect(crash.locator('.output')).toContainText('Stack 0');
  await crash.getByRole('button', { name: 'Restart worker' }).click();
  await expect(crash).toHaveCount(0);
  await expect(page.getByRole('treeitem', { name: /Adapted/ })).toContainText('387');
  expect(errors).toEqual([]);
});
