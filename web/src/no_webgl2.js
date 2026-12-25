// Shows a video in place of the demo in a browser with no WebGL 2.
//
// Most of these browsers are old, and cannot read the modules of the page. So this
// file is a classic script of its own, with only old JavaScript.
window.showNoWebGL2 = function () {
    var section = document.getElementById("no-webgl2");
    var video = section.querySelector("video");
    document.body.className = "no-webgl2";
    section.hidden = false;
    video.autoplay = !window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    // Only now does the browser load the video.
    video.src = video.getAttribute("data-src");
};

if (!window.WebGL2RenderingContext) {
    window.showNoWebGL2();
}
