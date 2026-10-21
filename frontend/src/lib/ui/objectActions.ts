// What can be done with a pipeline object: the "Next steps" of its Source tab and its context menu.

import type { PipelineObject } from '../api/types';
import { app } from '../state/app.svelte';

export interface ObjectAction {
  id: string;
  label: string;
  /** The usual next step. */
  primary?: boolean;
  /** Why the action is not possible now; unset if it is. */
  disabled?: string;
  /** More about what the action does. */
  hint?: string;
  run: () => unknown;
}

/** Why element data can not follow an operation on a forest that has some: t8code carries it only between
 * elements that are equal, children or parents of each other (t8_forest_iterate_replace). */
export const DATA_CAN_NOT_FOLLOW = {
  balance: 'Balancing may refine this forest by several levels, which its element data can not follow',
  subelements: 'Element data can not follow subelements',
};

/** Does the forest have element data? */
export function hasElementData(object: PipelineObject | null | undefined): boolean {
  return (object?.info.element_data?.length ?? 0) > 0;
}

export function objectActions(object: PipelineObject): ObjectAction[] {
  const fewRanks = (app.session?.np ?? 1) < 2 ? 'Needs at least 2 processes' : undefined;
  const id = object.id;
  const data = hasElementData(object);
  const actions: ObjectAction[] = [];
  const elementData = () => actions.push({ id: 'data', label: 'Element data…', run: () => app.openDialog('elementData', { forest: id }) });
  if (object.kind === 'cmesh') {
    actions.push({ id: 'forest', label: 'New forest…', primary: true, run: () => app.openDialog('forest', { cmesh: id }) });
    actions.push({ id: 'partition', label: 'Partition…', disabled: fewRanks, run: () => app.openDialog('partition', { cmesh: id }) });
  } else if (object.info.subelements) {
    actions.push({
      id: 'discard',
      label: 'Discard subelements',
      disabled: data ? DATA_CAN_NOT_FOLLOW.subelements : undefined,
      run: () => app.run('forest.discard_subelements', { forest: id }),
    });
    elementData();
  } else {
    actions.push({ id: 'adapt', label: 'Adapt…', primary: true, run: () => app.openDialog('adapt', { forest: id }) });
    elementData();
    actions.push({
      id: 'balance',
      label: 'Balance',
      disabled: data && !object.info.balanced ? DATA_CAN_NOT_FOLLOW.balance : undefined,
      run: () => app.run('forest.balance', { forest: id }),
    });
    actions.push({ id: 'partition', label: 'Partition', disabled: fewRanks, run: () => app.run('forest.partition', { forest: id }) });
    if (object.info.scheme === 'subelement') {
      actions.push({
        id: 'hanging',
        label: 'Remove hanging nodes',
        hint: 'Balances first if needed',
        disabled: data ? DATA_CAN_NOT_FOLLOW.subelements : undefined,
        run: () => app.run('forest.remove_hanging_nodes', { forest: id }),
      });
    }
  }
  actions.push({ id: 'export', label: 'Export VTK', run: () => app.exportVtk(object) });
  return actions;
}
