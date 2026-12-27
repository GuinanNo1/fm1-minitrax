// SPDX-License-Identifier: MPL-2.0
// A project of either pack, Circuit Tracks (convert.js) or Circuit Rhythm (rhythm.js), as the rest asks for it.
import * as tracks from './convert.js';
import * as rhythm from './rhythm.js';

const of = (project) => (project.rhythm ? rhythm : tracks);
export const sampleRows = (project) => of(project).sampleRows(project);
export const projectScript = (project, options) => of(project).projectScript(project, options);
export const fineTunes = (projects) => (projects.length ? of(projects[0]).fineTunes(projects) : new Map());      // (of one pack)
/** the samples a project plays, most played first */
export const usedSamples = (project) => sampleRows(project).sort((a, b) => b.hits - a.hits);
/** the longest any hit of a sample sounds, in seconds of it; null for all of it */
export const { heardOf } = rhythm;
