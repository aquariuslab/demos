/** True when a frame's field has the dimensions hello announced. */
export function frameFitsHello(frame, hello) {
  return frame.gx === hello.gx && frame.gy === hello.gy && frame.gz === hello.gz &&
    (frame.field.length === 0 || frame.field.length === hello.gx * hello.gy * hello.gz);
}
