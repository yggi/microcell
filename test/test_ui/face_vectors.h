#pragma once
// Lifted from yggi/music-commons contracts/face/vectors.json and lifted.json @ ecf80f1: the face contract's vectors,
// and fifth's face they name (itself from devices/fifth/layouts/face.json @ cec06b1), as text test_ui reads.
static const char* const FACE_VECTORS = R"json({
  "contract": "face",
  "version": 1,
  "lifted": "fifth is in lifted.json",
  "faces": {"phone":{"choices":[{"id":"dial","label":"Dial","tint":"#ff735f"},{"id":"lab","label":"Lab","tint":"#00c55b"},{"id":"mix","label":"Mix","tint":"#0eafff"}],"chosen":"dial","columns":[1,1,1],"areas":["screen screen screen","main main main","main main main","main main main","pages pages pages"],"cells":{"screen":{"kind":"screen"},"main":{"kind":"part","part":"{choice}-main"},"pages":{"kind":"keys","columns":3,"keys":[{"choice":"dial"},{"choice":"lab"},{"choice":"mix"}]}},"parts":{"dial-main":{"id":"dial-main","name":"Dial","children":[{"type":"xy","label":"Line","size":2,"rows":2,"bind":[{"kind":"nrpn","number":256,"axis":"x"},{"kind":"nrpn","number":257,"axis":"y"}]},{"type":"knob","label":"Cutoff","bind":[{"kind":"nrpn","number":258}]},{"type":"knob","label":"Decay","bind":[{"kind":"nrpn","number":259}]}]},"lab-main":{"id":"lab-main","name":"Lab","columns":4,"children":[{"type":"knob","label":"Wheel 1","bind":[{"kind":"nrpn","number":260}]},{"type":"knob","label":"Wheel 2","bind":[{"kind":"nrpn","number":261}]},{"type":"knob","label":"Wheel 3","bind":[{"kind":"nrpn","number":262}]},{"type":"knob","label":"Wheel 4","bind":[{"kind":"nrpn","number":263}]},{"type":"pads","label":"Kit","size":4}]},"mix-main":{"id":"mix-main","name":"Mix","children":[{"group":"Levels","columns":6,"children":[{"type":"fader","label":"1","rows":2,"bind":[{"kind":"nrpn","number":264}]},{"type":"fader","label":"2","rows":2,"bind":[{"kind":"nrpn","number":265}]},{"type":"fader","label":"3","rows":2,"bind":[{"kind":"nrpn","number":266}]},{"type":"fader","label":"4","rows":2,"bind":[{"kind":"nrpn","number":267}]},{"type":"fader","label":"5","rows":2,"bind":[{"kind":"nrpn","number":268}]},{"type":"fader","label":"6","rows":2,"bind":[{"kind":"nrpn","number":269}]}]}]}},"look":{"face":"#17181c","key":"#22242a","ink":"#e8e9ee","line":"#3a3d44"}},"tiny":{"choices":[{"id":"play","label":"Play"}],"chosen":"play","columns":["auto",1],"areas":["keys screen","keys main","keys main"],"cells":{"keys":{"kind":"keys","columns":1,"keys":[{"label":"Shift"},{"label":"Play","legend":"Stop"}]},"screen":{"kind":"screen"},"main":{"kind":"part","part":"play-main"}},"parts":{"play-main":{"id":"play-main","name":"Play","children":[{"type":"knob","label":"Tempo","bind":[{"kind":"nrpn","number":1}]},{"type":"knob","label":"Swing","bind":[{"kind":"nrpn","number":2}]}]}},"look":{"face":"#17181c","key":"#22242a","ink":"#e8e9ee","line":"#3a3d44"}},"widths":{"choices":[{"id":"one","label":"One"}],"chosen":"one","columns":["auto",2,1,"auto"],"areas":["a b b c","a d e c","f f e ."],"cells":{"a":{"kind":"screen"},"b":{"kind":"screen"},"c":{"kind":"screen"},"d":{"kind":"screen"},"e":{"kind":"screen"},"f":{"kind":"screen"}},"parts":{},"look":{"face":"#17181c","key":"#22242a","ink":"#e8e9ee","line":"#3a3d44"}}},
  "vectors": [
    {"kind":"problems","face":"fifth","problems":[]},
    {"kind":"problems","face":"phone","problems":[]},
    {"kind":"problems","face":"tiny","problems":[]},
    {"kind":"problems","face":"widths","problems":[]},
    {"kind":"problems","name":"a row short","face":{"choices":[{"id":"dial","label":"Dial","tint":"#ff735f"},{"id":"lab","label":"Lab","tint":"#00c55b"},{"id":"mix","label":"Mix","tint":"#0eafff"}],"chosen":"dial","columns":[1,1,1],"areas":["screen screen screen","main main main","main main main","main main main","pages pages"],"cells":{"screen":{"kind":"screen"},"main":{"kind":"part","part":"{choice}-main"},"pages":{"kind":"keys","columns":3,"keys":[{"choice":"dial"},{"choice":"lab"},{"choice":"mix"}]}},"parts":{"dial-main":{"id":"dial-main","name":"Dial","children":[{"type":"xy","label":"Line","size":2,"rows":2,"bind":[{"kind":"nrpn","number":256,"axis":"x"},{"kind":"nrpn","number":257,"axis":"y"}]},{"type":"knob","label":"Cutoff","bind":[{"kind":"nrpn","number":258}]},{"type":"knob","label":"Decay","bind":[{"kind":"nrpn","number":259}]}]},"lab-main":{"id":"lab-main","name":"Lab","columns":4,"children":[{"type":"knob","label":"Wheel 1","bind":[{"kind":"nrpn","number":260}]},{"type":"knob","label":"Wheel 2","bind":[{"kind":"nrpn","number":261}]},{"type":"knob","label":"Wheel 3","bind":[{"kind":"nrpn","number":262}]},{"type":"knob","label":"Wheel 4","bind":[{"kind":"nrpn","number":263}]},{"type":"pads","label":"Kit","size":4}]},"mix-main":{"id":"mix-main","name":"Mix","children":[{"group":"Levels","columns":6,"children":[{"type":"fader","label":"1","rows":2,"bind":[{"kind":"nrpn","number":264}]},{"type":"fader","label":"2","rows":2,"bind":[{"kind":"nrpn","number":265}]},{"type":"fader","label":"3","rows":2,"bind":[{"kind":"nrpn","number":266}]},{"type":"fader","label":"4","rows":2,"bind":[{"kind":"nrpn","number":267}]},{"type":"fader","label":"5","rows":2,"bind":[{"kind":"nrpn","number":268}]},{"type":"fader","label":"6","rows":2,"bind":[{"kind":"nrpn","number":269}]}]}]}},"look":{"face":"#17181c","key":"#22242a","ink":"#e8e9ee","line":"#3a3d44"}},"problems":["each row has 3 areas"]},
    {"kind":"problems","name":"an area not described, a gap not one","face":{"choices":[{"id":"dial","label":"Dial","tint":"#ff735f"},{"id":"lab","label":"Lab","tint":"#00c55b"},{"id":"mix","label":"Mix","tint":"#0eafff"}],"chosen":"dial","columns":[1,1,1],"areas":["screen clock .","main main main","main main main","main main main","pages pages pages"],"cells":{"screen":{"kind":"screen"},"main":{"kind":"part","part":"{choice}-main"},"pages":{"kind":"keys","columns":3,"keys":[{"choice":"dial"},{"choice":"lab"},{"choice":"mix"}]}},"parts":{"dial-main":{"id":"dial-main","name":"Dial","children":[{"type":"xy","label":"Line","size":2,"rows":2,"bind":[{"kind":"nrpn","number":256,"axis":"x"},{"kind":"nrpn","number":257,"axis":"y"}]},{"type":"knob","label":"Cutoff","bind":[{"kind":"nrpn","number":258}]},{"type":"knob","label":"Decay","bind":[{"kind":"nrpn","number":259}]}]},"lab-main":{"id":"lab-main","name":"Lab","columns":4,"children":[{"type":"knob","label":"Wheel 1","bind":[{"kind":"nrpn","number":260}]},{"type":"knob","label":"Wheel 2","bind":[{"kind":"nrpn","number":261}]},{"type":"knob","label":"Wheel 3","bind":[{"kind":"nrpn","number":262}]},{"type":"knob","label":"Wheel 4","bind":[{"kind":"nrpn","number":263}]},{"type":"pads","label":"Kit","size":4}]},"mix-main":{"id":"mix-main","name":"Mix","children":[{"group":"Levels","columns":6,"children":[{"type":"fader","label":"1","rows":2,"bind":[{"kind":"nrpn","number":264}]},{"type":"fader","label":"2","rows":2,"bind":[{"kind":"nrpn","number":265}]},{"type":"fader","label":"3","rows":2,"bind":[{"kind":"nrpn","number":266}]},{"type":"fader","label":"4","rows":2,"bind":[{"kind":"nrpn","number":267}]},{"type":"fader","label":"5","rows":2,"bind":[{"kind":"nrpn","number":268}]},{"type":"fader","label":"6","rows":2,"bind":[{"kind":"nrpn","number":269}]}]}]}},"look":{"face":"#17181c","key":"#22242a","ink":"#e8e9ee","line":"#3a3d44"}},"problems":["area clock is not described"]},
    {"kind":"problems","name":"the first choice not a choice","face":{"choices":[{"id":"dial","label":"Dial","tint":"#ff735f"},{"id":"lab","label":"Lab","tint":"#00c55b"},{"id":"mix","label":"Mix","tint":"#0eafff"}],"chosen":"call","columns":[1,1,1],"areas":["screen screen screen","main main main","main main main","main main main","pages pages pages"],"cells":{"screen":{"kind":"screen"},"main":{"kind":"part","part":"{choice}-main"},"pages":{"kind":"keys","columns":3,"keys":[{"choice":"dial"},{"choice":"lab"},{"choice":"mix"}]}},"parts":{"dial-main":{"id":"dial-main","name":"Dial","children":[{"type":"xy","label":"Line","size":2,"rows":2,"bind":[{"kind":"nrpn","number":256,"axis":"x"},{"kind":"nrpn","number":257,"axis":"y"}]},{"type":"knob","label":"Cutoff","bind":[{"kind":"nrpn","number":258}]},{"type":"knob","label":"Decay","bind":[{"kind":"nrpn","number":259}]}]},"lab-main":{"id":"lab-main","name":"Lab","columns":4,"children":[{"type":"knob","label":"Wheel 1","bind":[{"kind":"nrpn","number":260}]},{"type":"knob","label":"Wheel 2","bind":[{"kind":"nrpn","number":261}]},{"type":"knob","label":"Wheel 3","bind":[{"kind":"nrpn","number":262}]},{"type":"knob","label":"Wheel 4","bind":[{"kind":"nrpn","number":263}]},{"type":"pads","label":"Kit","size":4}]},"mix-main":{"id":"mix-main","name":"Mix","children":[{"group":"Levels","columns":6,"children":[{"type":"fader","label":"1","rows":2,"bind":[{"kind":"nrpn","number":264}]},{"type":"fader","label":"2","rows":2,"bind":[{"kind":"nrpn","number":265}]},{"type":"fader","label":"3","rows":2,"bind":[{"kind":"nrpn","number":266}]},{"type":"fader","label":"4","rows":2,"bind":[{"kind":"nrpn","number":267}]},{"type":"fader","label":"5","rows":2,"bind":[{"kind":"nrpn","number":268}]},{"type":"fader","label":"6","rows":2,"bind":[{"kind":"nrpn","number":269}]}]}]}},"look":{"face":"#17181c","key":"#22242a","ink":"#e8e9ee","line":"#3a3d44"}},"problems":["the choice made first, call, is not a choice"]},
    {"kind":"problems","name":"a choice's part missing","face":{"choices":[{"id":"dial","label":"Dial","tint":"#ff735f"},{"id":"lab","label":"Lab","tint":"#00c55b"},{"id":"mix","label":"Mix","tint":"#0eafff"}],"chosen":"dial","columns":[1,1,1],"areas":["screen screen screen","main main main","main main main","main main main","pages pages pages"],"cells":{"screen":{"kind":"screen"},"main":{"kind":"part","part":"{choice}-main"},"pages":{"kind":"keys","columns":3,"keys":[{"choice":"dial"},{"choice":"lab"},{"choice":"mix"}]}},"parts":{"dial-main":{"id":"dial-main","name":"Dial","children":[{"type":"xy","label":"Line","size":2,"rows":2,"bind":[{"kind":"nrpn","number":256,"axis":"x"},{"kind":"nrpn","number":257,"axis":"y"}]},{"type":"knob","label":"Cutoff","bind":[{"kind":"nrpn","number":258}]},{"type":"knob","label":"Decay","bind":[{"kind":"nrpn","number":259}]}]},"mix-main":{"id":"mix-main","name":"Mix","children":[{"group":"Levels","columns":6,"children":[{"type":"fader","label":"1","rows":2,"bind":[{"kind":"nrpn","number":264}]},{"type":"fader","label":"2","rows":2,"bind":[{"kind":"nrpn","number":265}]},{"type":"fader","label":"3","rows":2,"bind":[{"kind":"nrpn","number":266}]},{"type":"fader","label":"4","rows":2,"bind":[{"kind":"nrpn","number":267}]},{"type":"fader","label":"5","rows":2,"bind":[{"kind":"nrpn","number":268}]},{"type":"fader","label":"6","rows":2,"bind":[{"kind":"nrpn","number":269}]}]}]}},"look":{"face":"#17181c","key":"#22242a","ink":"#e8e9ee","line":"#3a3d44"}},"problems":["area main: no part lab-main"]},
    {"kind":"problems","name":"a plain part missing","face":{"choices":[{"id":"play","label":"Play"}],"chosen":"play","columns":["auto",1],"areas":["keys screen","keys main","keys main"],"cells":{"keys":{"kind":"keys","columns":1,"keys":[{"label":"Shift"},{"label":"Play","legend":"Stop"}]},"screen":{"kind":"screen"},"main":{"kind":"part","part":"perform"}},"parts":{"play-main":{"id":"play-main","name":"Play","children":[{"type":"knob","label":"Tempo","bind":[{"kind":"nrpn","number":1}]},{"type":"knob","label":"Swing","bind":[{"kind":"nrpn","number":2}]}]}},"look":{"face":"#17181c","key":"#22242a","ink":"#e8e9ee","line":"#3a3d44"}},"problems":["area main: no part perform"]},
    {"kind":"problems","name":"a key for no choice","face":{"choices":[{"id":"dial","label":"Dial","tint":"#ff735f"},{"id":"lab","label":"Lab","tint":"#00c55b"},{"id":"mix","label":"Mix","tint":"#0eafff"}],"chosen":"dial","columns":[1,1,1],"areas":["screen screen screen","main main main","main main main","main main main","pages pages pages"],"cells":{"screen":{"kind":"screen"},"main":{"kind":"part","part":"{choice}-main"},"pages":{"kind":"keys","columns":4,"keys":[{"choice":"dial"},{"choice":"lab"},{"choice":"mix"},{"choice":"call"}]}},"parts":{"dial-main":{"id":"dial-main","name":"Dial","children":[{"type":"xy","label":"Line","size":2,"rows":2,"bind":[{"kind":"nrpn","number":256,"axis":"x"},{"kind":"nrpn","number":257,"axis":"y"}]},{"type":"knob","label":"Cutoff","bind":[{"kind":"nrpn","number":258}]},{"type":"knob","label":"Decay","bind":[{"kind":"nrpn","number":259}]}]},"lab-main":{"id":"lab-main","name":"Lab","columns":4,"children":[{"type":"knob","label":"Wheel 1","bind":[{"kind":"nrpn","number":260}]},{"type":"knob","label":"Wheel 2","bind":[{"kind":"nrpn","number":261}]},{"type":"knob","label":"Wheel 3","bind":[{"kind":"nrpn","number":262}]},{"type":"knob","label":"Wheel 4","bind":[{"kind":"nrpn","number":263}]},{"type":"pads","label":"Kit","size":4}]},"mix-main":{"id":"mix-main","name":"Mix","children":[{"group":"Levels","columns":6,"children":[{"type":"fader","label":"1","rows":2,"bind":[{"kind":"nrpn","number":264}]},{"type":"fader","label":"2","rows":2,"bind":[{"kind":"nrpn","number":265}]},{"type":"fader","label":"3","rows":2,"bind":[{"kind":"nrpn","number":266}]},{"type":"fader","label":"4","rows":2,"bind":[{"kind":"nrpn","number":267}]},{"type":"fader","label":"5","rows":2,"bind":[{"kind":"nrpn","number":268}]},{"type":"fader","label":"6","rows":2,"bind":[{"kind":"nrpn","number":269}]}]}]}},"look":{"face":"#17181c","key":"#22242a","ink":"#e8e9ee","line":"#3a3d44"}},"problems":["area pages: no choice call"]},
    {"kind":"problems","name":"an area not a rectangle","face":{"choices":[{"id":"dial","label":"Dial","tint":"#ff735f"},{"id":"lab","label":"Lab","tint":"#00c55b"},{"id":"mix","label":"Mix","tint":"#0eafff"}],"chosen":"dial","columns":[1,1,1],"areas":["screen screen main","main main main","main main main","main main main","pages pages pages"],"cells":{"screen":{"kind":"screen"},"main":{"kind":"part","part":"{choice}-main"},"pages":{"kind":"keys","columns":3,"keys":[{"choice":"dial"},{"choice":"lab"},{"choice":"mix"}]}},"parts":{"dial-main":{"id":"dial-main","name":"Dial","children":[{"type":"xy","label":"Line","size":2,"rows":2,"bind":[{"kind":"nrpn","number":256,"axis":"x"},{"kind":"nrpn","number":257,"axis":"y"}]},{"type":"knob","label":"Cutoff","bind":[{"kind":"nrpn","number":258}]},{"type":"knob","label":"Decay","bind":[{"kind":"nrpn","number":259}]}]},"lab-main":{"id":"lab-main","name":"Lab","columns":4,"children":[{"type":"knob","label":"Wheel 1","bind":[{"kind":"nrpn","number":260}]},{"type":"knob","label":"Wheel 2","bind":[{"kind":"nrpn","number":261}]},{"type":"knob","label":"Wheel 3","bind":[{"kind":"nrpn","number":262}]},{"type":"knob","label":"Wheel 4","bind":[{"kind":"nrpn","number":263}]},{"type":"pads","label":"Kit","size":4}]},"mix-main":{"id":"mix-main","name":"Mix","children":[{"group":"Levels","columns":6,"children":[{"type":"fader","label":"1","rows":2,"bind":[{"kind":"nrpn","number":264}]},{"type":"fader","label":"2","rows":2,"bind":[{"kind":"nrpn","number":265}]},{"type":"fader","label":"3","rows":2,"bind":[{"kind":"nrpn","number":266}]},{"type":"fader","label":"4","rows":2,"bind":[{"kind":"nrpn","number":267}]},{"type":"fader","label":"5","rows":2,"bind":[{"kind":"nrpn","number":268}]},{"type":"fader","label":"6","rows":2,"bind":[{"kind":"nrpn","number":269}]}]}]}},"look":{"face":"#17181c","key":"#22242a","ink":"#e8e9ee","line":"#3a3d44"}},"problems":["area main is not a rectangle"]},
    {"kind":"problems","name":"everything at once","face":{"choices":[{"id":"dial","label":"Dial","tint":"#ff735f"},{"id":"lab","label":"Lab","tint":"#00c55b"},{"id":"mix","label":"Mix","tint":"#0eafff"}],"chosen":"x","columns":[1,1,1],"areas":["screen hint","main main","pages main"],"cells":{"screen":{"kind":"screen"},"main":{"kind":"part","part":"{choice}-main"},"pages":{"kind":"keys","columns":3,"keys":[{"choice":"dial"},{"choice":"lab"},{"choice":"mix"}]}},"parts":{"dial-main":{"id":"dial-main","name":"Dial","children":[{"type":"xy","label":"Line","size":2,"rows":2,"bind":[{"kind":"nrpn","number":256,"axis":"x"},{"kind":"nrpn","number":257,"axis":"y"}]},{"type":"knob","label":"Cutoff","bind":[{"kind":"nrpn","number":258}]},{"type":"knob","label":"Decay","bind":[{"kind":"nrpn","number":259}]}]},"mix-main":{"id":"mix-main","name":"Mix","children":[{"group":"Levels","columns":6,"children":[{"type":"fader","label":"1","rows":2,"bind":[{"kind":"nrpn","number":264}]},{"type":"fader","label":"2","rows":2,"bind":[{"kind":"nrpn","number":265}]},{"type":"fader","label":"3","rows":2,"bind":[{"kind":"nrpn","number":266}]},{"type":"fader","label":"4","rows":2,"bind":[{"kind":"nrpn","number":267}]},{"type":"fader","label":"5","rows":2,"bind":[{"kind":"nrpn","number":268}]},{"type":"fader","label":"6","rows":2,"bind":[{"kind":"nrpn","number":269}]}]}]}},"look":{"face":"#17181c","key":"#22242a","ink":"#e8e9ee","line":"#3a3d44"}},"problems":["each row has 3 areas","area hint is not described","the choice made first, x, is not a choice","area main: no part lab-main","area main is not a rectangle"]},
    {"kind":"layout","face":"fifth","box":{"x":0,"y":0,"w":1280,"h":720},"gap":8,"auto":{},"areas":[{"name":"screen","x":0,"y":0,"w":763,"h":96},{"name":"transport","x":771,"y":0,"w":509,"h":96},{"name":"pages","x":0,"y":104,"w":1280,"h":96},{"name":"main","x":0,"y":208,"w":1280,"h":512}]},
    {"kind":"layout","face":"fifth","box":{"x":0,"y":64,"w":1280,"h":656},"gap":8,"auto":{},"areas":[{"name":"screen","x":0,"y":64,"w":763,"h":86},{"name":"transport","x":771,"y":64,"w":509,"h":86},{"name":"pages","x":0,"y":158,"w":1280,"h":86},{"name":"main","x":0,"y":252,"w":1280,"h":462}]},
    {"kind":"layout","face":"phone","box":{"x":0,"y":0,"w":320,"h":240},"gap":4,"auto":{},"areas":[{"name":"screen","x":0,"y":0,"w":320,"h":44},{"name":"main","x":0,"y":48,"w":320,"h":140},{"name":"pages","x":0,"y":192,"w":320,"h":44}]},
    {"kind":"layout","face":"phone","box":{"x":2,"y":2,"w":317,"h":236},"gap":3,"auto":{},"areas":[{"name":"screen","x":2,"y":2,"w":317,"h":44},{"name":"main","x":2,"y":49,"w":317,"h":138},{"name":"pages","x":2,"y":190,"w":317,"h":44}]},
    {"kind":"layout","face":"tiny","box":{"x":0,"y":0,"w":128,"h":128},"gap":2,"auto":{"keys":40},"areas":[{"name":"keys","x":0,"y":0,"w":40,"h":127},{"name":"screen","x":42,"y":0,"w":86,"h":41},{"name":"main","x":42,"y":43,"w":86,"h":84}]},
    {"kind":"layout","face":"tiny","box":{"x":0,"y":0,"w":128,"h":128},"gap":2,"auto":{},"areas":[{"name":"keys","x":0,"y":0,"w":0,"h":127},{"name":"screen","x":2,"y":0,"w":126,"h":41},{"name":"main","x":2,"y":43,"w":126,"h":84}]},
    {"kind":"layout","face":"widths","box":{"x":0,"y":0,"w":500,"h":200},"gap":10,"auto":{"a":50,"b":999,"c":30,"d":999,"e":999,"f":999},"areas":[{"name":"a","x":0,"y":0,"w":50,"h":130},{"name":"b","x":60,"y":0,"w":400,"h":60},{"name":"c","x":470,"y":0,"w":30,"h":130},{"name":"d","x":60,"y":70,"w":260,"h":60},{"name":"e","x":330,"y":70,"w":130,"h":130},{"name":"f","x":0,"y":140,"w":320,"h":60}]},
    {"kind":"layout","face":"widths","box":{"x":10,"y":20,"w":100,"h":100},"gap":10,"auto":{"a":80,"c":80},"areas":[{"name":"a","x":10,"y":20,"w":80,"h":62},{"name":"b","x":100,"y":20,"w":10,"h":26},{"name":"c","x":120,"y":20,"w":80,"h":62},{"name":"d","x":100,"y":56,"w":0,"h":26},{"name":"e","x":110,"y":56,"w":0,"h":62},{"name":"f","x":10,"y":92,"w":90,"h":26}]},
    {"kind":"panel","face":"fifth","part":"transport","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":7,"controls":[{"x":0,"y":0,"w":173,"h":520},{"x":181,"y":0,"w":173,"h":520},{"x":362,"y":0,"w":354,"h":520},{"x":724,"y":0,"w":354,"h":520},{"x":1086,"y":0,"w":173,"h":520}]},
    {"kind":"panel","face":"fifth","part":"play-main","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":8,"controls":[{"x":0,"y":0,"w":1264,"h":97},{"x":0,"y":105,"w":1264,"h":202},{"x":0,"y":315,"w":1264,"h":202}]},
    {"kind":"panel","face":"fifth","part":"sound-main","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":8,"controls":[{"x":0,"y":0,"w":1264,"h":97},{"x":0,"y":105,"w":787,"h":412},{"x":795,"y":105,"w":151,"h":97},{"x":954,"y":105,"w":151,"h":97},{"x":1113,"y":105,"w":151,"h":97},{"x":795,"y":210,"w":151,"h":97},{"x":954,"y":210,"w":310,"h":97},{"x":795,"y":315,"w":151,"h":97},{"x":954,"y":315,"w":151,"h":97},{"x":1113,"y":315,"w":151,"h":97},{"x":795,"y":420,"w":151,"h":97},{"x":954,"y":420,"w":151,"h":97},{"x":1113,"y":420,"w":151,"h":97}]},
    {"kind":"panel","face":"fifth","part":"tone-main","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":8,"controls":[{"x":0,"y":0,"w":1264,"h":97},{"x":0,"y":105,"w":469,"h":202},{"x":477,"y":105,"w":469,"h":202},{"x":954,"y":105,"w":151,"h":202},{"x":1113,"y":105,"w":151,"h":202},{"x":0,"y":315,"w":1264,"h":202}]},
    {"kind":"panel","face":"fifth","part":"steps-main","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":8,"controls":[{"x":0,"y":0,"w":1264,"h":67},{"x":0,"y":75,"w":1264,"h":217},{"x":0,"y":300,"w":1264,"h":67},{"x":0,"y":375,"w":151,"h":67},{"x":159,"y":375,"w":151,"h":67},{"x":318,"y":375,"w":151,"h":67},{"x":477,"y":375,"w":151,"h":67},{"x":636,"y":375,"w":151,"h":67},{"x":795,"y":375,"w":151,"h":67},{"x":954,"y":375,"w":151,"h":67},{"x":1113,"y":375,"w":151,"h":67},{"x":0,"y":450,"w":151,"h":67},{"x":159,"y":450,"w":151,"h":67},{"x":318,"y":450,"w":151,"h":67},{"x":477,"y":450,"w":151,"h":67},{"x":636,"y":450,"w":151,"h":67},{"x":795,"y":450,"w":151,"h":67}]},
    {"kind":"panel","face":"fifth","part":"euclid-main","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":8,"controls":[{"x":0,"y":0,"w":1264,"h":80},{"x":0,"y":88,"w":1264,"h":256},{"x":0,"y":352,"w":151,"h":80},{"x":159,"y":352,"w":151,"h":80},{"x":318,"y":352,"w":151,"h":80},{"x":477,"y":352,"w":151,"h":80},{"x":636,"y":352,"w":151,"h":80},{"x":795,"y":352,"w":151,"h":80},{"x":954,"y":352,"w":151,"h":80},{"x":1113,"y":352,"w":151,"h":80},{"x":0,"y":440,"w":151,"h":80},{"x":159,"y":440,"w":151,"h":80},{"x":318,"y":440,"w":151,"h":80},{"x":477,"y":440,"w":151,"h":80},{"x":636,"y":440,"w":151,"h":80},{"x":795,"y":440,"w":151,"h":80},{"x":954,"y":440,"w":151,"h":80},{"x":1113,"y":440,"w":151,"h":80}]},
    {"kind":"panel","face":"fifth","part":"cells-main","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":8,"controls":[{"x":0,"y":0,"w":1264,"h":412},{"x":0,"y":420,"w":310,"h":97},{"x":318,"y":420,"w":310,"h":97},{"x":636,"y":420,"w":151,"h":97},{"x":795,"y":420,"w":151,"h":97},{"x":954,"y":420,"w":310,"h":97}]},
    {"kind":"panel","face":"fifth","part":"mixer-main","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":8,"controls":[{"x":0,"y":0,"w":151,"h":80},{"x":159,"y":0,"w":151,"h":80},{"x":318,"y":0,"w":151,"h":80},{"x":477,"y":0,"w":151,"h":80},{"x":636,"y":0,"w":151,"h":80},{"x":795,"y":0,"w":151,"h":80},{"x":954,"y":0,"w":151,"h":80},{"x":1113,"y":0,"w":151,"h":80},{"x":0,"y":88,"w":151,"h":256},{"x":159,"y":88,"w":151,"h":256},{"x":318,"y":88,"w":151,"h":256},{"x":477,"y":88,"w":151,"h":256},{"x":636,"y":88,"w":151,"h":256},{"x":795,"y":88,"w":151,"h":256},{"x":954,"y":88,"w":151,"h":256},{"x":1113,"y":88,"w":151,"h":256},{"x":0,"y":352,"w":151,"h":80},{"x":159,"y":352,"w":151,"h":80},{"x":318,"y":352,"w":151,"h":80},{"x":477,"y":352,"w":151,"h":80},{"x":636,"y":352,"w":151,"h":80},{"x":795,"y":352,"w":151,"h":80},{"x":954,"y":352,"w":151,"h":80},{"x":1113,"y":352,"w":151,"h":80},{"x":0,"y":440,"w":151,"h":80},{"x":159,"y":440,"w":151,"h":80},{"x":318,"y":440,"w":151,"h":80},{"x":477,"y":440,"w":151,"h":80},{"x":636,"y":440,"w":151,"h":80},{"x":795,"y":440,"w":151,"h":80},{"x":954,"y":440,"w":151,"h":80},{"x":1113,"y":440,"w":151,"h":80}]},
    {"kind":"panel","face":"fifth","part":"l6-main","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":8,"controls":[{"x":0,"y":0,"w":151,"h":80},{"x":159,"y":0,"w":151,"h":80},{"x":318,"y":0,"w":151,"h":80},{"x":477,"y":0,"w":151,"h":80},{"x":636,"y":0,"w":151,"h":80},{"x":795,"y":0,"w":151,"h":80},{"x":954,"y":0,"w":151,"h":80},{"x":1113,"y":0,"w":151,"h":80},{"x":0,"y":88,"w":151,"h":256},{"x":159,"y":88,"w":151,"h":256},{"x":318,"y":88,"w":151,"h":256},{"x":477,"y":88,"w":151,"h":256},{"x":636,"y":88,"w":151,"h":256},{"x":795,"y":88,"w":151,"h":256},{"x":954,"y":88,"w":151,"h":256},{"x":1113,"y":88,"w":151,"h":256},{"x":0,"y":352,"w":151,"h":80},{"x":159,"y":352,"w":151,"h":80},{"x":318,"y":352,"w":151,"h":80},{"x":477,"y":352,"w":151,"h":80},{"x":636,"y":352,"w":151,"h":80},{"x":795,"y":352,"w":151,"h":80},{"x":954,"y":352,"w":151,"h":80},{"x":1113,"y":352,"w":151,"h":80},{"x":0,"y":440,"w":151,"h":80},{"x":159,"y":440,"w":151,"h":80},{"x":318,"y":440,"w":151,"h":80},{"x":477,"y":440,"w":151,"h":80},{"x":636,"y":440,"w":151,"h":80},{"x":795,"y":440,"w":151,"h":80},{"x":954,"y":440,"w":151,"h":80},{"x":1113,"y":440,"w":151,"h":80}]},
    {"kind":"panel","face":"fifth","part":"fx-main","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":8,"controls":[{"x":0,"y":0,"w":151,"h":202},{"x":159,"y":0,"w":151,"h":202},{"x":318,"y":0,"w":151,"h":202},{"x":477,"y":0,"w":151,"h":202},{"x":636,"y":0,"w":151,"h":202},{"x":795,"y":0,"w":151,"h":202},{"x":954,"y":0,"w":151,"h":202},{"x":1113,"y":0,"w":151,"h":202},{"x":0,"y":210,"w":1264,"h":307}]},
    {"kind":"panel","face":"fifth","part":"keys-main","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":4,"controls":[{"x":0,"y":0,"w":310,"h":344},{"x":318,"y":0,"w":310,"h":344},{"x":636,"y":0,"w":310,"h":344},{"x":954,"y":0,"w":310,"h":168},{"x":954,"y":176,"w":310,"h":168},{"x":0,"y":352,"w":310,"h":168},{"x":318,"y":352,"w":310,"h":168},{"x":636,"y":352,"w":628,"h":168}]},
    {"kind":"panel","face":"fifth","part":"routes-main","box":{"x":0,"y":0,"w":1264,"h":520},"gap":8,"columns":8,"controls":[{"x":0,"y":0,"w":151,"h":80},{"x":159,"y":0,"w":151,"h":80},{"x":318,"y":0,"w":151,"h":80},{"x":477,"y":0,"w":151,"h":80},{"x":636,"y":0,"w":151,"h":80},{"x":795,"y":0,"w":151,"h":80},{"x":954,"y":0,"w":151,"h":80},{"x":1113,"y":0,"w":151,"h":80},{"x":0,"y":88,"w":151,"h":80},{"x":159,"y":88,"w":151,"h":80},{"x":318,"y":88,"w":151,"h":80},{"x":477,"y":88,"w":151,"h":80},{"x":636,"y":88,"w":151,"h":80},{"x":795,"y":88,"w":151,"h":80},{"x":954,"y":88,"w":151,"h":80},{"x":1113,"y":88,"w":151,"h":80},{"x":0,"y":176,"w":151,"h":80},{"x":159,"y":176,"w":151,"h":80},{"x":318,"y":176,"w":151,"h":80},{"x":477,"y":176,"w":151,"h":80},{"x":636,"y":176,"w":151,"h":80},{"x":795,"y":176,"w":151,"h":80},{"x":954,"y":176,"w":151,"h":80},{"x":1113,"y":176,"w":151,"h":80},{"x":0,"y":264,"w":151,"h":80},{"x":159,"y":264,"w":151,"h":80},{"x":318,"y":264,"w":151,"h":80},{"x":477,"y":264,"w":151,"h":80},{"x":636,"y":264,"w":151,"h":80},{"x":795,"y":264,"w":151,"h":80},{"x":954,"y":264,"w":151,"h":80},{"x":1113,"y":264,"w":151,"h":80},{"x":0,"y":352,"w":151,"h":80},{"x":159,"y":352,"w":151,"h":80},{"x":318,"y":352,"w":151,"h":80},{"x":477,"y":352,"w":151,"h":80},{"x":636,"y":352,"w":151,"h":80},{"x":795,"y":352,"w":151,"h":80},{"x":954,"y":352,"w":151,"h":80},{"x":1113,"y":352,"w":151,"h":80},{"x":0,"y":440,"w":151,"h":80},{"x":159,"y":440,"w":151,"h":80},{"x":318,"y":440,"w":151,"h":80},{"x":477,"y":440,"w":151,"h":80},{"x":636,"y":440,"w":151,"h":80},{"x":795,"y":440,"w":151,"h":80},{"x":954,"y":440,"w":151,"h":80},{"x":1113,"y":440,"w":151,"h":80}]},
    {"kind":"panel","face":"phone","part":"dial-main","box":{"x":0,"y":0,"w":320,"h":160},"gap":4,"columns":4,"controls":[{"x":0,"y":0,"w":158,"h":160},{"x":162,"y":0,"w":77,"h":78},{"x":243,"y":0,"w":77,"h":78}]},
    {"kind":"panel","face":"phone","part":"lab-main","box":{"x":0,"y":0,"w":320,"h":160},"gap":4,"columns":4,"controls":[{"x":0,"y":0,"w":77,"h":78},{"x":81,"y":0,"w":77,"h":78},{"x":162,"y":0,"w":77,"h":78},{"x":243,"y":0,"w":77,"h":78},{"x":0,"y":82,"w":320,"h":78}]},
    {"kind":"panel","face":"phone","part":"mix-main","box":{"x":0,"y":0,"w":320,"h":160},"gap":4,"columns":6,"controls":[{"x":0,"y":0,"w":50,"h":160},{"x":54,"y":0,"w":50,"h":160},{"x":108,"y":0,"w":50,"h":160},{"x":162,"y":0,"w":50,"h":160},{"x":216,"y":0,"w":50,"h":160},{"x":270,"y":0,"w":50,"h":160}]},
    {"kind":"panel","face":"tiny","part":"play-main","box":{"x":44,"y":44,"w":84,"h":84},"gap":2,"columns":2,"controls":[{"x":44,"y":44,"w":41,"h":84},{"x":87,"y":44,"w":41,"h":84}]}
  ]
}
)json";
static const char* const FACE_LIFTED = R"json({
 "lifted": "Lifted from yggi/microcell devices/fifth/layouts/face.json @ cec06b1 (read): fifth's face, the Tab5's 1280 x 720 screen, also in its manifest as layouts.face",
 "faces": {
  "fifth": {
   "choices": [
    {
     "id": "play",
     "label": "Play",
     "tint": "#C8908D"
    },
    {
     "id": "sound",
     "label": "Sound",
     "tint": "#D1A792"
    },
    {
     "id": "tone",
     "label": "Tone",
     "tint": "#DEC19C"
    },
    {
     "id": "steps",
     "label": "Steps",
     "tint": "#E7DAA7"
    },
    {
     "id": "euclid",
     "label": "Euclid",
     "tint": "#CFDCAB"
    },
    {
     "id": "cells",
     "label": "Cells",
     "tint": "#9CCAB1"
    },
    {
     "id": "mixer",
     "label": "Mixer",
     "tint": "#92B8C7"
    },
    {
     "id": "l6",
     "label": "L6max",
     "tint": "#949FC8"
    },
    {
     "id": "fx",
     "label": "FX",
     "tint": "#A89ACA"
    },
    {
     "id": "keys",
     "label": "Keys",
     "tint": "#C19DCA"
    },
    {
     "id": "routes",
     "label": "Routes",
     "tint": "#D3A5BE"
    }
   ],
   "chosen": "play",
   "columns": [
    3,
    2
   ],
   "areas": [
    "screen transport",
    "pages pages",
    "main main",
    "main main",
    "main main",
    "main main",
    "main main"
   ],
   "cells": {
    "screen": {
     "kind": "screen"
    },
    "transport": {
     "kind": "part",
     "part": "transport"
    },
    "pages": {
     "kind": "keys",
     "keys": [
      {
       "choice": "play"
      },
      {
       "choice": "sound"
      },
      {
       "choice": "tone"
      },
      {
       "choice": "steps"
      },
      {
       "choice": "euclid"
      },
      {
       "choice": "cells"
      },
      {
       "choice": "mixer"
      },
      {
       "choice": "l6"
      },
      {
       "choice": "fx"
      },
      {
       "choice": "keys"
      },
      {
       "choice": "routes"
      }
     ],
     "columns": 11
    },
    "main": {
     "kind": "part",
     "part": "{choice}-main"
    }
   },
   "parts": {
    "transport": {
     "id": "fifth-transport",
     "name": "Transport",
     "channel": 1,
     "children": [
      {
       "group": "transport",
       "label": "Transport",
       "columns": 7,
       "children": [
        {
         "type": "switch",
         "id": "play",
         "label": "Play",
         "bind": [
          {
           "kind": "nrpn",
           "number": 1,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "tint": "@150/62/56",
         "view": "play"
        },
        {
         "type": "switch",
         "id": "record",
         "label": "Record",
         "bind": [
          {
           "kind": "nrpn",
           "number": 3,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "tint": "@0/78/52",
         "view": "record"
        },
        {
         "type": "knob",
         "id": "bpm",
         "label": "Tempo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 0,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "size": 2,
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "swing",
         "label": "Swing",
         "bind": [
          {
           "kind": "nrpn",
           "number": 2,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "size": 2
        },
        {
         "type": "button",
         "id": "panic",
         "label": "Panic",
         "bind": [
          {
           "kind": "nrpn",
           "number": 4,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        }
       ]
      }
     ]
    },
    "play-main": {
     "id": "fifth-play",
     "name": "Play",
     "channel": 1,
     "children": [
      {
       "group": "play",
       "label": "Play",
       "columns": 8,
       "children": [
        {
         "type": "tracks",
         "id": "tracks",
         "label": "Tracks",
         "size": 8,
         "hold": "mute"
        },
        {
         "type": "steps",
         "id": "steps",
         "label": "Steps",
         "size": 8,
         "rows": 2
        },
        {
         "type": "keyboard",
         "id": "keys",
         "label": "Keys",
         "size": 8,
         "rows": 2,
         "low": 48,
         "high": 72
        }
       ]
      }
     ]
    },
    "sound-main": {
     "id": "fifth-sound",
     "name": "Sound",
     "channel": 1,
     "children": [
      {
       "group": "sound",
       "label": "Sound",
       "columns": 8,
       "children": [
        {
         "type": "tracks",
         "id": "tracks",
         "label": "Tracks",
         "size": 8,
         "hold": "mute"
        },
        {
         "type": "program",
         "id": "program",
         "label": "Program",
         "bind": [
          {
           "kind": "nrpn",
           "number": 258,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ],
         "size": 5,
         "rows": 4
        },
        {
         "type": "knob",
         "id": "volume",
         "label": "Volume",
         "bind": [
          {
           "kind": "nrpn",
           "number": 260,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "knob",
         "id": "pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 261,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "knob",
         "id": "reverb",
         "label": "Reverb",
         "bind": [
          {
           "kind": "nrpn",
           "number": 262,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "knob",
         "id": "chorus",
         "label": "Chorus",
         "bind": [
          {
           "kind": "nrpn",
           "number": 263,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "curve",
         "id": "filter",
         "label": "Filter",
         "view": "lowpass",
         "size": 2,
         "tint": "@180/62/56",
         "bind": [
          {
           "kind": "nrpn",
           "number": 264,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track",
           "role": "cutoff"
          },
          {
           "kind": "nrpn",
           "number": 265,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track",
           "role": "resonance"
          }
         ]
        },
        {
         "type": "knob",
         "id": "macro1",
         "label": "Macro 1",
         "bind": [
          {
           "kind": "nrpn",
           "number": 281,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "knob",
         "id": "macro2",
         "label": "Macro 2",
         "bind": [
          {
           "kind": "nrpn",
           "number": 282,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "switch",
         "id": "transpose_follow",
         "label": "Transposes",
         "bind": [
          {
           "kind": "nrpn",
           "number": 271,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "switch",
         "id": "scale_lock",
         "label": "Scale lock",
         "bind": [
          {
           "kind": "nrpn",
           "number": 272,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "switch",
         "id": "mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 269,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "switch",
         "id": "solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 270,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        }
       ]
      }
     ]
    },
    "tone-main": {
     "id": "fifth-tone",
     "name": "Tone",
     "channel": 1,
     "children": [
      {
       "group": "tone",
       "label": "Tone",
       "columns": 8,
       "children": [
        {
         "type": "tracks",
         "id": "tracks",
         "label": "Tracks",
         "size": 8,
         "hold": "mute"
        },
        {
         "type": "curve",
         "id": "envelope",
         "label": "Envelope",
         "view": "envelope",
         "size": 3,
         "rows": 2,
         "tint": "@60/62/56",
         "bind": [
          {
           "kind": "nrpn",
           "number": 266,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track",
           "role": "attack"
          },
          {
           "kind": "nrpn",
           "number": 267,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track",
           "role": "decay"
          },
          {
           "kind": "nrpn",
           "number": 268,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track",
           "role": "release"
          }
         ]
        },
        {
         "type": "curve",
         "id": "vibrato",
         "label": "Vibrato",
         "view": "vibrato",
         "size": 3,
         "rows": 2,
         "tint": "@270/62/56",
         "bind": [
          {
           "kind": "nrpn",
           "number": 277,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track",
           "role": "rate"
          },
          {
           "kind": "nrpn",
           "number": 278,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track",
           "role": "depth"
          },
          {
           "kind": "nrpn",
           "number": 279,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track",
           "role": "delay"
          }
         ]
        },
        {
         "type": "knob",
         "id": "glide",
         "label": "Glide",
         "bind": [
          {
           "kind": "nrpn",
           "number": 276,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ],
         "rows": 2
        },
        {
         "type": "knob",
         "id": "expression",
         "label": "Expression",
         "bind": [
          {
           "kind": "nrpn",
           "number": 280,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ],
         "rows": 2
        },
        {
         "type": "keyboard",
         "id": "keys",
         "label": "Keys",
         "size": 8,
         "rows": 2,
         "low": 48,
         "high": 72
        }
       ]
      }
     ]
    },
    "steps-main": {
     "id": "fifth-steps",
     "name": "Steps",
     "channel": 1,
     "children": [
      {
       "group": "steps",
       "label": "Steps",
       "columns": 8,
       "children": [
        {
         "type": "tracks",
         "id": "tracks",
         "label": "Tracks",
         "size": 8,
         "hold": "mute"
        },
        {
         "type": "steps",
         "id": "steps",
         "label": "Steps",
         "size": 8,
         "rows": 3
        },
        {
         "type": "drums",
         "id": "drums",
         "label": "Drum lanes",
         "size": 8
        },
        {
         "type": "knob",
         "id": "length",
         "label": "Length",
         "bind": [
          {
           "kind": "nrpn",
           "number": 273,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "rate",
         "label": "Rate",
         "bind": [
          {
           "kind": "nrpn",
           "number": 274,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "knob",
         "id": "swing",
         "label": "Swing",
         "bind": [
          {
           "kind": "nrpn",
           "number": 275,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "knob",
         "id": "gate",
         "label": "Gate",
         "bind": [
          {
           "kind": "nrpn",
           "number": 283,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "knob",
         "id": "prob_bias",
         "label": "Prob bias",
         "bind": [
          {
           "kind": "nrpn",
           "number": 284,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "switch",
         "id": "record",
         "label": "Record",
         "bind": [
          {
           "kind": "nrpn",
           "number": 3,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "record"
        },
        {
         "type": "action",
         "id": "rotate_left",
         "label": "Rotate left"
        },
        {
         "type": "action",
         "id": "rotate_right",
         "label": "Rotate right"
        },
        {
         "type": "action",
         "id": "duplicate",
         "label": "Copy 1-16"
        },
        {
         "type": "action",
         "id": "clear_lane",
         "label": "Clear lane",
         "hold": "confirm"
        },
        {
         "type": "action",
         "id": "clear_pattern",
         "label": "Clear all",
         "hold": "confirm"
        },
        {
         "type": "action",
         "id": "patterns",
         "label": "Patterns",
         "tint": "@90/62/56"
        },
        {
         "type": "switch",
         "id": "mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 269,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        },
        {
         "type": "switch",
         "id": "solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 270,
           "range": [
            0,
            16383
           ],
           "channel": 1,
           "follow": "track"
          }
         ]
        }
       ]
      }
     ]
    },
    "euclid-main": {
     "id": "fifth-euclid",
     "name": "Euclid",
     "channel": 1,
     "children": [
      {
       "group": "euclid",
       "label": "Euclid",
       "columns": 8,
       "children": [
        {
         "type": "tracks",
         "id": "tracks",
         "label": "Tracks",
         "size": 8,
         "hold": "mute"
        },
        {
         "type": "euclid",
         "id": "euclid",
         "label": "Lanes",
         "size": 8,
         "rows": 3
        },
        {
         "type": "encoder",
         "id": "euclid_0",
         "label": "Lane",
         "bank": "euclid",
         "enc": 0
        },
        {
         "type": "encoder",
         "id": "euclid_1",
         "label": "Steps",
         "bank": "euclid",
         "enc": 1
        },
        {
         "type": "encoder",
         "id": "euclid_2",
         "label": "Pulses",
         "bank": "euclid",
         "enc": 2
        },
        {
         "type": "encoder",
         "id": "euclid_3",
         "label": "Rotate",
         "bank": "euclid",
         "enc": 3
        },
        {
         "type": "encoder",
         "id": "euclid_4",
         "label": "Gate",
         "bank": "euclid",
         "enc": 4
        },
        {
         "type": "encoder",
         "id": "euclid_5",
         "label": "Prob",
         "bank": "euclid",
         "enc": 5
        },
        {
         "type": "encoder",
         "id": "euclid_6",
         "label": "Mutate",
         "bank": "euclid",
         "enc": 6
        },
        {
         "type": "encoder",
         "id": "euclid_7",
         "label": "Arp or vel",
         "bank": "euclid",
         "enc": 7
        },
        {
         "type": "encoder",
         "id": "rate_0",
         "label": "Lane rate",
         "bank": "rate",
         "enc": 0
        },
        {
         "type": "encoder",
         "id": "lanes_1",
         "label": "All prob",
         "bank": "lanes",
         "enc": 1
        },
        {
         "type": "encoder",
         "id": "lanes_2",
         "label": "Accent",
         "bank": "lanes",
         "enc": 2
        },
        {
         "type": "encoder",
         "id": "lanes_3",
         "label": "New steps",
         "bank": "lanes",
         "enc": 3
        },
        {
         "type": "encoder",
         "id": "lanes_4",
         "label": "New vel",
         "bank": "lanes",
         "enc": 4
        },
        {
         "type": "encoder",
         "id": "lanes_5",
         "label": "New gate",
         "bank": "lanes",
         "enc": 5
        },
        {
         "type": "encoder",
         "id": "lanes_6",
         "label": "New prob",
         "bank": "lanes",
         "enc": 6
        },
        {
         "type": "action",
         "id": "euclid_clear_lane",
         "label": "Clear lane",
         "hold": "confirm"
        }
       ]
      }
     ]
    },
    "cells-main": {
     "id": "fifth-cells",
     "name": "Cells",
     "channel": 1,
     "children": [
      {
       "group": "cells",
       "label": "Cells",
       "columns": 8,
       "children": [
        {
         "type": "cells",
         "id": "cells",
         "label": "Bars",
         "size": 8,
         "rows": 4
        },
        {
         "type": "encoder",
         "id": "cells_0",
         "label": "Bar",
         "bank": "cells",
         "enc": 0,
         "size": 2
        },
        {
         "type": "encoder",
         "id": "cells_1",
         "label": "Loop",
         "bank": "cells",
         "enc": 1,
         "size": 2
        },
        {
         "type": "switch",
         "id": "cells_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 64,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "cells_transpose",
         "label": "Transposes",
         "bind": [
          {
           "kind": "nrpn",
           "number": 65,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "action",
         "id": "cells_cue_reset",
         "label": "Cue reset",
         "size": 2
        }
       ]
      }
     ]
    },
    "mixer-main": {
     "id": "fifth-mixer",
     "name": "Mixer",
     "channel": 1,
     "children": [
      {
       "group": "mixer",
       "label": "Mixer",
       "columns": 8,
       "children": [
        {
         "type": "knob",
         "id": "t1_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 261,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "t2_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 293,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "t3_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 325,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "t4_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 357,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "t5_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 389,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "t6_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 421,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "t7_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 453,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "t8_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 485,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "fader",
         "id": "t1_volume",
         "label": "T1",
         "bind": [
          {
           "kind": "nrpn",
           "number": 260,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "t2_volume",
         "label": "T2",
         "bind": [
          {
           "kind": "nrpn",
           "number": 292,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "t3_volume",
         "label": "T3",
         "bind": [
          {
           "kind": "nrpn",
           "number": 324,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "t4_volume",
         "label": "T4",
         "bind": [
          {
           "kind": "nrpn",
           "number": 356,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "t5_volume",
         "label": "T5",
         "bind": [
          {
           "kind": "nrpn",
           "number": 388,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "t6_volume",
         "label": "T6",
         "bind": [
          {
           "kind": "nrpn",
           "number": 420,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "t7_volume",
         "label": "T7",
         "bind": [
          {
           "kind": "nrpn",
           "number": 452,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "t8_volume",
         "label": "T8",
         "bind": [
          {
           "kind": "nrpn",
           "number": 484,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "switch",
         "id": "t1_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 269,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t2_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 301,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t3_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 333,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t4_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 365,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t5_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 397,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t6_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 429,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t7_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 461,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t8_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 493,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t1_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 270,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t2_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 302,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t3_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 334,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t4_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 366,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t5_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 398,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t6_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 430,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t7_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 462,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t8_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 494,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        }
       ]
      }
     ]
    },
    "l6-main": {
     "id": "fifth-l6",
     "name": "L6max",
     "channel": 1,
     "children": [
      {
       "group": "l6",
       "label": "L6max",
       "columns": 8,
       "children": [
        {
         "type": "knob",
         "id": "l6_1_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 769,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "l6_2_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 777,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "l6_3_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 785,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "l6_4_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 793,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "l6_5_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 801,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "l6_6_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 809,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "l6_7_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 817,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "l6_8_pan",
         "label": "Pan",
         "bind": [
          {
           "kind": "nrpn",
           "number": 825,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "fader",
         "id": "l6_1_level",
         "label": "Ch 1",
         "bind": [
          {
           "kind": "nrpn",
           "number": 768,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "l6_2_level",
         "label": "Ch 2",
         "bind": [
          {
           "kind": "nrpn",
           "number": 776,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "l6_3_level",
         "label": "Ch 3",
         "bind": [
          {
           "kind": "nrpn",
           "number": 784,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "l6_4_level",
         "label": "Ch 4",
         "bind": [
          {
           "kind": "nrpn",
           "number": 792,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "l6_5_level",
         "label": "Ch 5",
         "bind": [
          {
           "kind": "nrpn",
           "number": 800,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "l6_6_level",
         "label": "Ch 6",
         "bind": [
          {
           "kind": "nrpn",
           "number": 808,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "l6_7_level",
         "label": "Ch 7",
         "bind": [
          {
           "kind": "nrpn",
           "number": 816,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "fader",
         "id": "l6_8_level",
         "label": "Ch 8",
         "bind": [
          {
           "kind": "nrpn",
           "number": 824,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 3
        },
        {
         "type": "switch",
         "id": "l6_1_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 770,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_2_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 778,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_3_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 786,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_4_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 794,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_5_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 802,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_6_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 810,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_7_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 818,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_8_mute",
         "label": "Mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 826,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_1_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 771,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_2_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 779,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_3_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 787,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_4_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 795,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_5_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 803,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_6_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 811,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_7_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 819,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "l6_8_solo",
         "label": "Solo",
         "bind": [
          {
           "kind": "nrpn",
           "number": 827,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        }
       ]
      }
     ]
    },
    "fx-main": {
     "id": "fifth-fx",
     "name": "Effects",
     "channel": 1,
     "children": [
      {
       "group": "fx",
       "label": "Effects",
       "columns": 8,
       "children": [
        {
         "type": "knob",
         "id": "sam_volume",
         "label": "SAM volume",
         "bind": [
          {
           "kind": "nrpn",
           "number": 32,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 2
        },
        {
         "type": "knob",
         "id": "sam_reverb_type",
         "label": "Reverb",
         "bind": [
          {
           "kind": "nrpn",
           "number": 33,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 2
        },
        {
         "type": "knob",
         "id": "sam_reverb_level",
         "label": "Rev level",
         "bind": [
          {
           "kind": "nrpn",
           "number": 34,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 2
        },
        {
         "type": "knob",
         "id": "sam_reverb_time",
         "label": "Rev time",
         "bind": [
          {
           "kind": "nrpn",
           "number": 35,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 2
        },
        {
         "type": "knob",
         "id": "sam_chorus_type",
         "label": "Chorus",
         "bind": [
          {
           "kind": "nrpn",
           "number": 36,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 2
        },
        {
         "type": "knob",
         "id": "sam_chorus_level",
         "label": "Cho level",
         "bind": [
          {
           "kind": "nrpn",
           "number": 37,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 2
        },
        {
         "type": "knob",
         "id": "sam_chorus_depth",
         "label": "Cho depth",
         "bind": [
          {
           "kind": "nrpn",
           "number": 38,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 2
        },
        {
         "type": "knob",
         "id": "circuit_filter",
         "label": "Circuit filter",
         "bind": [
          {
           "kind": "nrpn",
           "number": 48,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 2,
         "view": "bipolar"
        },
        {
         "type": "perform",
         "id": "perform",
         "label": "Perform",
         "size": 8,
         "rows": 3
        }
       ]
      }
     ]
    },
    "keys-main": {
     "id": "fifth-keys",
     "name": "Keys and Cells",
     "channel": 1,
     "children": [
      {
       "group": "keys",
       "label": "Keys and Cells",
       "columns": 4,
       "children": [
        {
         "type": "knob",
         "id": "keys_root",
         "label": "Root",
         "bind": [
          {
           "kind": "nrpn",
           "number": 16,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 2,
         "view": "spinner",
         "format": "note"
        },
        {
         "type": "knob",
         "id": "keys_scale",
         "label": "Scale",
         "bind": [
          {
           "kind": "nrpn",
           "number": 17,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 2,
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "keys_quantize",
         "label": "Takes effect",
         "bind": [
          {
           "kind": "nrpn",
           "number": 19,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "rows": 2,
         "view": "segments"
        },
        {
         "type": "switch",
         "id": "keys_scale_lock",
         "label": "Scale lock",
         "bind": [
          {
           "kind": "nrpn",
           "number": 18,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "keys_bass_split",
         "label": "Bass split",
         "bind": [
          {
           "kind": "nrpn",
           "number": 20,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "cells_mute",
         "label": "Cells mute",
         "bind": [
          {
           "kind": "nrpn",
           "number": 64,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "cells_transpose",
         "label": "Cells transpose",
         "bind": [
          {
           "kind": "nrpn",
           "number": 65,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "knob",
         "id": "l6_channel",
         "label": "L6max channel",
         "bind": [
          {
           "kind": "nrpn",
           "number": 1008,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "size": 2,
         "view": "spinner"
        }
       ]
      }
     ]
    },
    "routes-main": {
     "id": "fifth-routes",
     "name": "Tracks: route, channel, program",
     "channel": 1,
     "children": [
      {
       "group": "routes",
       "label": "Tracks: route, channel, program",
       "columns": 8,
       "children": [
        {
         "type": "knob",
         "id": "t1_route",
         "label": "T1 route",
         "bind": [
          {
           "kind": "nrpn",
           "number": 256,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "segments"
        },
        {
         "type": "knob",
         "id": "t2_route",
         "label": "T2 route",
         "bind": [
          {
           "kind": "nrpn",
           "number": 288,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "segments"
        },
        {
         "type": "knob",
         "id": "t3_route",
         "label": "T3 route",
         "bind": [
          {
           "kind": "nrpn",
           "number": 320,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "segments"
        },
        {
         "type": "knob",
         "id": "t4_route",
         "label": "T4 route",
         "bind": [
          {
           "kind": "nrpn",
           "number": 352,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "segments"
        },
        {
         "type": "knob",
         "id": "t5_route",
         "label": "T5 route",
         "bind": [
          {
           "kind": "nrpn",
           "number": 384,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "segments"
        },
        {
         "type": "knob",
         "id": "t6_route",
         "label": "T6 route",
         "bind": [
          {
           "kind": "nrpn",
           "number": 416,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "segments"
        },
        {
         "type": "knob",
         "id": "t7_route",
         "label": "T7 route",
         "bind": [
          {
           "kind": "nrpn",
           "number": 448,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "segments"
        },
        {
         "type": "knob",
         "id": "t8_route",
         "label": "T8 route",
         "bind": [
          {
           "kind": "nrpn",
           "number": 480,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "segments"
        },
        {
         "type": "knob",
         "id": "t1_channel",
         "label": "Channel",
         "bind": [
          {
           "kind": "nrpn",
           "number": 257,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t2_channel",
         "label": "Channel",
         "bind": [
          {
           "kind": "nrpn",
           "number": 289,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t3_channel",
         "label": "Channel",
         "bind": [
          {
           "kind": "nrpn",
           "number": 321,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t4_channel",
         "label": "Channel",
         "bind": [
          {
           "kind": "nrpn",
           "number": 353,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t5_channel",
         "label": "Channel",
         "bind": [
          {
           "kind": "nrpn",
           "number": 385,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t6_channel",
         "label": "Channel",
         "bind": [
          {
           "kind": "nrpn",
           "number": 417,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t7_channel",
         "label": "Channel",
         "bind": [
          {
           "kind": "nrpn",
           "number": 449,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t8_channel",
         "label": "Channel",
         "bind": [
          {
           "kind": "nrpn",
           "number": 481,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t1_program",
         "label": "Program",
         "bind": [
          {
           "kind": "nrpn",
           "number": 258,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t2_program",
         "label": "Program",
         "bind": [
          {
           "kind": "nrpn",
           "number": 290,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t3_program",
         "label": "Program",
         "bind": [
          {
           "kind": "nrpn",
           "number": 322,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t4_program",
         "label": "Program",
         "bind": [
          {
           "kind": "nrpn",
           "number": 354,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t5_program",
         "label": "Program",
         "bind": [
          {
           "kind": "nrpn",
           "number": 386,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t6_program",
         "label": "Program",
         "bind": [
          {
           "kind": "nrpn",
           "number": 418,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t7_program",
         "label": "Program",
         "bind": [
          {
           "kind": "nrpn",
           "number": 450,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t8_program",
         "label": "Program",
         "bind": [
          {
           "kind": "nrpn",
           "number": 482,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t1_bank",
         "label": "Bank",
         "bind": [
          {
           "kind": "nrpn",
           "number": 259,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t2_bank",
         "label": "Bank",
         "bind": [
          {
           "kind": "nrpn",
           "number": 291,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t3_bank",
         "label": "Bank",
         "bind": [
          {
           "kind": "nrpn",
           "number": 323,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t4_bank",
         "label": "Bank",
         "bind": [
          {
           "kind": "nrpn",
           "number": 355,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t5_bank",
         "label": "Bank",
         "bind": [
          {
           "kind": "nrpn",
           "number": 387,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t6_bank",
         "label": "Bank",
         "bind": [
          {
           "kind": "nrpn",
           "number": 419,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t7_bank",
         "label": "Bank",
         "bind": [
          {
           "kind": "nrpn",
           "number": 451,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "knob",
         "id": "t8_bank",
         "label": "Bank",
         "bind": [
          {
           "kind": "nrpn",
           "number": 483,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ],
         "view": "spinner"
        },
        {
         "type": "switch",
         "id": "t1_transpose_follow",
         "label": "Transposes",
         "bind": [
          {
           "kind": "nrpn",
           "number": 271,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t2_transpose_follow",
         "label": "Transposes",
         "bind": [
          {
           "kind": "nrpn",
           "number": 303,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t3_transpose_follow",
         "label": "Transposes",
         "bind": [
          {
           "kind": "nrpn",
           "number": 335,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t4_transpose_follow",
         "label": "Transposes",
         "bind": [
          {
           "kind": "nrpn",
           "number": 367,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t5_transpose_follow",
         "label": "Transposes",
         "bind": [
          {
           "kind": "nrpn",
           "number": 399,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t6_transpose_follow",
         "label": "Transposes",
         "bind": [
          {
           "kind": "nrpn",
           "number": 431,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t7_transpose_follow",
         "label": "Transposes",
         "bind": [
          {
           "kind": "nrpn",
           "number": 463,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t8_transpose_follow",
         "label": "Transposes",
         "bind": [
          {
           "kind": "nrpn",
           "number": 495,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t1_scale_lock",
         "label": "Scale lock",
         "bind": [
          {
           "kind": "nrpn",
           "number": 272,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t2_scale_lock",
         "label": "Scale lock",
         "bind": [
          {
           "kind": "nrpn",
           "number": 304,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t3_scale_lock",
         "label": "Scale lock",
         "bind": [
          {
           "kind": "nrpn",
           "number": 336,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t4_scale_lock",
         "label": "Scale lock",
         "bind": [
          {
           "kind": "nrpn",
           "number": 368,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t5_scale_lock",
         "label": "Scale lock",
         "bind": [
          {
           "kind": "nrpn",
           "number": 400,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t6_scale_lock",
         "label": "Scale lock",
         "bind": [
          {
           "kind": "nrpn",
           "number": 432,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t7_scale_lock",
         "label": "Scale lock",
         "bind": [
          {
           "kind": "nrpn",
           "number": 464,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        },
        {
         "type": "switch",
         "id": "t8_scale_lock",
         "label": "Scale lock",
         "bind": [
          {
           "kind": "nrpn",
           "number": 496,
           "range": [
            0,
            16383
           ],
           "channel": 1
          }
         ]
        }
       ]
      }
     ]
    }
   },
   "look": {
    "face": "#090909",
    "key": "#242424",
    "ink": "#ededed",
    "line": "#404040",
    "accent": "#6195d4"
   }
  }
 }
}
)json";
