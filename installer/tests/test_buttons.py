import unittest

import app

try:
    import tkinter as tk
    ROOT = tk.Tk()
except Exception:   # no display (e.g. a headless CI runner)
    ROOT = None


@unittest.skipIf(ROOT is None, 'needs a display')
class ClickOnRelease(unittest.TestCase):
    def setUp(self):
        self.frame = tk.Frame(ROOT, width=200, height=100)
        self.frame.pack()
        self.addCleanup(self.frame.destroy)

    def widget(self, clicks):
        w = tk.Label(self.frame, text='button', width=20, height=3)
        w.place(x=0, y=0)
        app.on_click(w, lambda e: clicks.append(w))
        ROOT.update()
        return w

    def test_press_and_release_inside_fires_once(self):
        clicks = []
        w = self.widget(clicks)
        w.event_generate('<ButtonPress-1>', x=5, y=5)
        self.assertEqual(clicks, [])   # nothing happens on the press
        w.event_generate('<ButtonRelease-1>', x=5, y=5)
        self.assertEqual(clicks, [w])

    def test_release_on_a_widget_drawn_after_the_press_does_nothing(self):
        # The DONE screen's button replaced the screen on its press, and the rest of the click picked
        # the cart mode drawn in the same spot.
        clicks = []
        first = self.widget(clicks)
        first.event_generate('<ButtonPress-1>', x=5, y=5)
        first.destroy()
        second = self.widget(clicks)
        second.event_generate('<ButtonRelease-1>', x=5, y=5)
        self.assertEqual(clicks, [])

    def test_dragging_off_before_release_cancels(self):
        clicks = []
        w = self.widget(clicks)
        w.event_generate('<ButtonPress-1>', x=5, y=5)
        w.event_generate('<ButtonRelease-1>', x=w.winfo_width() + 10, y=5)
        self.assertEqual(clicks, [])

    def test_pixel_button_runs_its_command_on_release(self):
        ran = []
        b = app.PixelButton(self.frame, 'OK', lambda: ran.append(1), ('Helvetica', 12))
        b.place(x=0, y=0)
        ROOT.update()
        b.event_generate('<ButtonPress-1>', x=3, y=3)
        self.assertEqual(ran, [])
        b.event_generate('<ButtonRelease-1>', x=3, y=3)
        self.assertEqual(ran, [1])


if __name__ == '__main__':
    unittest.main()
