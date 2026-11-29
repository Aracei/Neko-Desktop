#pragma once
#include <algorithm>
#include <cmath>
struct Motion {
    double x=0,y=0,vx=0,vy=0,idle=0,animation=0;
    int direction=0,phase=0,pose=0;
    bool chasing=false,randomTarget=false;
    double targetX=0,targetY=0;
    void update(double seconds, double tx, double ty, bool enabled,
                int speed, int distance, int response, int frameMs, bool sleep, int sleepSeconds) {
        const double dt=std::min(seconds,0.05);
        double dx=tx-x,dy=ty-y,d=std::hypot(dx,dy);
        if(!enabled) chasing=false;
        else if(!chasing && d>distance+5) chasing=true;
        else if(chasing && d<=distance) chasing=false;
        double target=chasing?std::min(double(speed),std::max(0.0,d-distance)*3):0;
        double blend=1-std::exp(-dt*response);
        vx+=((d>0?dx/d*target:0)-vx)*blend;
        vy+=((d>0?dy/d*target:0)-vy)*blend;
        if(target==0 && std::hypot(vx,vy)<0.5) vx=vy=0;
        x+=vx*dt;y+=vy*dt;
        if(enabled && chasing && d>distance && std::hypot(tx-x,ty-y)<=distance){
            x=tx-dx/d*distance;y=ty-dy/d*distance;vx=vy=0;chasing=false;
        }
        double velocity=std::hypot(vx,vy);
        if(velocity>0.5) {
            idle=0;
            double angle=std::atan2(vy,vx),old=direction*(3.141592653589793/4);
            double diff=std::remainder(angle-old,2*3.141592653589793);
            if(std::abs(diff)>3.141592653589793/8+0.10)
                direction=(int(std::round(angle/(3.141592653589793/4)))+8)%8;
            animation+=seconds*std::clamp(velocity/100.0,0.5,1.5);
            const double period=frameMs/1000.0;
            while(animation>=period){animation-=period;phase=1-phase;}
            pose=3+direction*2+phase;
        } else {
            idle+=seconds;
            if(sleep && idle>=sleepSeconds) pose=1+(int((idle-sleepSeconds)/0.5)%2);
            else pose=0;
            animation=0;
            if(randomTarget && !chasing) randomTarget=false;
        }
    }
};

