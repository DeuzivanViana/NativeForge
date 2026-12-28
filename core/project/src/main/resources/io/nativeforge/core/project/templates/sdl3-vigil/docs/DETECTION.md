# How it detects

The same code runs on the phone and on the ESP32, in fixed memory, a few milliseconds per picture on a phone.

1. **Grid.** The picture (gray, 320 × 240 by default) becomes cells of 4 × 4 pixels. Each has a brightness and a texture.
   Averages take the camera's noise away.
2. **Background.** Every cell learns how it usually looks and how much it usually flickers. A tree in the wind flickers a lot,
   so it needs a bigger change than a wall. The brightness of the whole picture is followed first, so a cloud or the camera's
   automatic exposure is not a change everywhere.
3. **Blobs.** Neighboring cells that changed become one thing with a place and a size.
4. **Tracks.** A thing has to be seen in several pictures. Something that moves goes somewhere.
5. **What is it?**
   - **Light**: the brightness changed but the texture below it did not, or the whole room changed at once.
   - **Tamper**: nearly all texture is gone, or everything is somewhere else: the lens was covered, or the camera turned.
   - **Person**: a classifier (histograms of oriented gradients and a linear support vector machine, with the weights of the
     Daimler data set) looks at a few windows around the moving thing in each picture. It must agree more than once. The heat
     sensor of the Arduino lowers what it asks for.
   - **Motion**: what moves and is none of these.
   - **Shadow**: darker, with the same texture. It is left out, unless the sensitivity is **Max**: then everything that changes for
     two pictures is **Motion**, with 50% certainty when nothing else speaks for it.
6. **Alarm.** `vision/watcher.cpp` turns this into an event that begins with the first proof and ends after some quiet seconds.
   It has the name of the most important thing that was in it.

## How good it is

On OpenCV's `vtest.avi` (795 pictures of people walking across a square, seen from above), a person was reported in 90% of the
pictures at 320 × 240 and in 49% at 160 × 120. Drawn scenes with noise, slow changes of light and moving leaves raised no alarm.

Where it is wrong:

- People further away than about a tenth of the picture's height are only **Motion**. **Sharp** helps.
- People who sit, lie down or are cut off by the edge are often only **Motion**: the classifier learned standing ones.
- Tall things that move, such as a coat on a hanger, may be taken for a **Person** with a low percentage.
- The edge of a cloud's shadow can be taken for a **Light**.
- A phone that shakes sees movement everywhere.

It tells that somebody is there, not who it is. It is no replacement for an alarm system with certified sensors.

## Faint shadows, or a view through a hole

Choose **Max**. In drawn scenes, a soft shadow that took 6% to 10% of the light was seen, on a wall and through a small hole, and
nothing was reported while the scene was still. High missed nearly all of them. What stays where it is stops counting after some
seconds. Real light is less calm than a drawing: clouds, trees, insects and screens will record too. Fix the phone well, put the
lens close to the hole, so it fills the picture, and use **Sharp** for a small one. What passes within one picture (a
tenth of a second) is missed.
