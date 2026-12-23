#!/bin/bash

cd ./build && cmake --build . && cd .. && ./build/http_server
