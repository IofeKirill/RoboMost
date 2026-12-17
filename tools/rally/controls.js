    const rallyOptions=document.createElement("div");
    rallyOptions.id="rallyOptions";
    const rallyChoice=(name,caption,entries)=>{
      const label=document.createElement("label"), box=document.createElement("select");
      label.textContent=caption;
      box.id="rally-"+name;
      for(const [key,text] of entries)box.add(new Option(text,key));
      label.append(box);rallyOptions.append(label);
      return box;
    };
    const grid=rallyChoice("stage","Старт",[["qualifying","Квалификация"],["final","Финал"]]);
    const variety=rallyChoice("obstacles","Препятствия",[["random","Случайные препятствия"],["none","Без препятствий"],["all","Все препятствия"]]);
    const directionChoice=rallyChoice("direction","Направление движения",[["auto","Случайное направление"],["cw","По часовой стрелке"],["ccw","Против часовой стрелки"]]);
    const generateRally=menuButton(rallyOptions,"Новый вариант ралли",()=>variant.click());
    groundControls.prepend(rallyOptions);
    function rallySelection(){
      return {stage:grid.value,obstacles:variety.value,direction:directionChoice.value};
    }
    function syncRally(field,disabled){
      rallyOptions.hidden=!field.presetId?.startsWith("rally");
      generateRally.disabled=disabled;
      if(field.rally && field.seed!==syncRally.seed) {
        syncRally.seed=field.seed;
        grid.value=field.rally.stage;
        variety.value=field.rally.obstacles;
        directionChoice.value=field.rally.direction;
      }
    }
