import { SPRAY_GLSL } from './spray.js';

// The visible water is reconstructed from local particle density. The
// height estimate is used only for lighting and identifying the inlet.
export const WATER_GLSL = `
uniform vec3 uImpact;


${SPRAY_GLSL}
`;
